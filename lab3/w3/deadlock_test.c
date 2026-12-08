/* The program runs a series of small tests of multithreading scenarios
 * where different threads try to access the same resources simultaneously.
 * Currently, the locking order can and often does lead to deadlocks.
 *
 * Edit the `mutex_circle_thread` and `mutex_rand_thread` functions so that
 * the locking order does not result in deadlocks.
 *
 * IMPORTANT! - Waiting for SLEEP_MS ms after every lock ensures that every
 * deadlock is guaranteed wherever it is a race condition. This is done only
 * for demonstration purposes here. In regular code we want as little delay
 * as possible when occupying resources.
 */
#define _POSIX_C_SOURCE 200809L

#include "utils.h"

#include <stdbool.h>

#define TEST_SIZE 16
#define TEST_REPEATS 4
#define SLEEP_MS 5
#define RANDOM_LOCKS 3

// Contains data for a single `mutex_circle_thread` thread (STAGE 1).
struct mutex_circle
{
    // the position in the circle of threads, `0 <= n < TEST_SIZE`
    size_t n;
    // array of `TEST_SIZE` mutexes
    pthread_mutex_t *mutexes;
    // points to the flag switched when the test is done for this thread
    bool *done;
};

/// STAGE 1: Testing deadlocks at the table of dining philosophers.
// Every thread receives a position `n` in the circle. It needs to lock
// the `n`-th and `n+1`-th mutex at the same time before the task is done.
// Mutex indices wrap: ~~mutexes[TEST_SIZE]~~ -> mutexes[0].
void *mutex_circle_thread(void *arg)
{
    struct mutex_circle *mc = arg;

    // TODO: make i1 and i2 correct
    int i1 = mc->n;
    int i2 = (mc->n + 1) % TEST_SIZE;

    // DOPISANA ZAMIANA, zeby nie doszlo do deadlock!!!
    // Bez zamiany: wątki 0..14 biorą (0,1), (1,2)...,
    // a wątek 15 bierze (15,0) -> każdy trzyma swój pierwszy mutex i czeka w kółko na drugi (deadlock).
    // Po zamianie (zawsze najpierw mniejszy indeks):
    // wątek 15 bierze (0,15), więc ściga się z wątkiem 0 o mutex 0, zostawiając mutex 15 wolny dla wątku 14.
    if (i1 > i2)
    {
        int tmp = i1;
        i1 = i2;
        i2 = tmp;
    }

    pthread_mutex_lock(&mc->mutexes[i1]);
    msleep(SLEEP_MS);
    pthread_mutex_lock(&mc->mutexes[i2]);
    msleep(SLEEP_MS);
    pthread_mutex_unlock(&mc->mutexes[i1]);
    pthread_mutex_unlock(&mc->mutexes[i2]);
    *mc->done = true;
    free(arg);
    return NULL;
}

/// END STAGE 1

// Contains data for a single `mutex_rand_thread` thread (STAGE 2).
struct mutex_rand
{
    // a random seed, guaranteed to be unique between threads in one test
    unsigned seed;
    // array of `TEST_SIZE` mutexes
    pthread_mutex_t *mutexes;
    // points to the flag switched when the test is done for this thread
    bool *done;
};

/// STAGE 2: Testing randomly chosen mutex deadlocks.
// Every thread needs to lock `RANDOM_LOCKS` mutexes before the task
// is considered done. The locks need to be randomly chosen with uniform
// probability distribution (already implemented).
void *mutex_rand_thread(void *arg)
{
    struct mutex_rand *mr = arg;
    int i[RANDOM_LOCKS];
    for (int j = 0; j < RANDOM_LOCKS; j++) // tablica losowych, niepowtarzajacych sie liczb z zakresu 0...TEST_SIZE - 1
    // dla kazdego watku jest wylosowana inna tablica
    {
        i[j] = rand_r(&mr->seed) % (TEST_SIZE - j);
        for (int k = 0; k < j; k++)
            for (int l = 0; l < j; l++)
                if (i[l] == i[j])
                    i[j] = TEST_SIZE - l - 1;
    }

    // TODO: fix deadlock below
    // DOPISANA ZMIANA, czyli sortowanie babelkowe
    // Bez sortowania: wątek A może wylosować [11, 3], a B [3, 11]
    // więc każdy blokuje swój pierwszy mutex i czeka na drugi (deadlock).
    // Po sortowaniu rosnącym:
    // wszystkie wątki blokują mutexy od najmniejszego indeksu do największego ([3, 11]), co przerywa cykl.
    for (int j = 0; j < RANDOM_LOCKS - 1; j++)
    {
        for (int k = 0; k < RANDOM_LOCKS - j - 1; k++)
        {
            if (i[k] > i[k + 1])
            {
                int tmp = i[k];
                i[k] = i[k + 1];
                i[k + 1] = tmp;
            }
        }
    }

    for (int j = 0; j < RANDOM_LOCKS; j++)
    {
        pthread_mutex_lock(&mr->mutexes[i[j]]);
        msleep(SLEEP_MS);
    }
    for (int j = 0; j < RANDOM_LOCKS; j++)
    {
        pthread_mutex_unlock(&mr->mutexes[i[j]]);
    }
    // END TODO

    *mr->done = true;
    free(arg);
    return NULL;
}

/// END STAGE 2

// Contains data for a set of threads in a single test.
// In this demonstration it needs to be allocated on the heap so that it
// remains valid memory when we abandon the threads assuming a deadlock.
struct test_set
{
    pthread_mutex_t mutexes[TEST_SIZE];
    pthread_t threads[TEST_SIZE];
    bool done[TEST_SIZE];
};

int test_mutex_circle()
{
    struct test_set *t = malloc(sizeof(struct test_set));
    if (!t)
        return -1;
    *t = (struct test_set){};
    for (int i = 0; i < TEST_SIZE; i++)
        pthread_mutex_init(&t->mutexes[i], NULL);
    for (int i = 0; i < TEST_SIZE; i++)
    {
        struct mutex_circle *arg = malloc(sizeof(struct mutex_circle));
        arg->mutexes = t->mutexes;
        arg->n = i;
        arg->done = &t->done[i];
        pthread_create(&t->threads[i], NULL, mutex_circle_thread, arg);
    }
    msleep(3 * SLEEP_MS * TEST_SIZE);

    int unready = 0;
    for (int i = 0; i < TEST_SIZE; i++)
        if (!t->done[i])
            unready++;
    if (unready)
        return unready; // cleanup impossible, deadlock detected

    for (int i = 0; i < TEST_SIZE; i++)
        pthread_join(t->threads[i], NULL);
    for (int i = 0; i < TEST_SIZE; i++)
        pthread_mutex_destroy(&t->mutexes[i]);
    free(t);
    return 0;
}

int test_mutex_rand()
{
    struct test_set *t = malloc(sizeof(struct test_set));
    if (!t)
        return -1;
    *t = (struct test_set){};
    for (int i = 0; i < TEST_SIZE; i++)
        pthread_mutex_init(&t->mutexes[i], NULL);
    for (int i = 0; i < TEST_SIZE; i++)
    {
        struct mutex_rand *arg = malloc(sizeof(struct mutex_rand));
        arg->mutexes = t->mutexes;
        arg->seed = i;
        arg->done = &t->done[i];
        pthread_create(&t->threads[i], NULL, mutex_rand_thread, arg);
    }
    msleep(4 * SLEEP_MS * TEST_SIZE * 2);

    int unready = 0;
    for (int i = 0; i < TEST_SIZE; i++)
        if (!t->done[i])
            unready++;
    if (unready)
        return unready; // cleanup impossible, deadlock detected

    for (int i = 0; i < TEST_SIZE; i++)
        pthread_join(t->threads[i], NULL);
    for (int i = 0; i < TEST_SIZE; i++)
        pthread_mutex_destroy(&t->mutexes[i]);
    free(t);
    return 0;
}

int main(void)
{
    int failed = 0;
    printf("Circle tests: number of blocked threads\n");
    for (int i = 0; i < TEST_REPEATS; i++)
    {
        int result = test_mutex_circle();
        printf(" - %d: %d (%s)\n", i, result, result == 0 ? "success" : "failure");
        if (result)
            failed++;
    }
    printf("\t%d failed circle tests\n", failed);
    int fc = failed;
    printf("Random tests: number of blocked threads\n");
    for (int i = 0; i < TEST_REPEATS; i++)
    {
        int result = test_mutex_rand();
        printf(" - %d: %d (%s)\n", i, result, result == 0 ? "success" : "failure");
        if (result)
            failed++;
    }
    printf("\t%d failed random tests\n", failed - fc);

    return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
