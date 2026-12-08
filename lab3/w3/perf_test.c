#define _POSIX_C_SOURCE 200809L

#include "utils.h"

#define S1_ITERS 10000000
#define S2_ITERS 1000

// STAGE 1: mutex performance test

// simple baseline loop - nothing to do here
double baseline_bench()
{
    double start = now(CLOCK_MONOTONIC);

    size_t i = 0;
    while (i < S1_ITERS)
    {
        i++;
    }

    return elapsed(CLOCK_MONOTONIC, start);
}

// TODO: implement here a test similar to baseline_bench,
// but each increment should be done with locked mutex
double mutex_bench()
{
    pthread_mutex_t mutex; // dajemy to poza mierzeniem czasu, zeby zmierzyc koszt pojedynczego lock i unlock
    if (pthread_mutex_init(&mutex, NULL) != 0)
        return -1.0;

    double start = now(CLOCK_MONOTONIC);

    size_t i = 0;
    while (i < S1_ITERS)
    {
        pthread_mutex_lock(&mutex);
        i++;
        pthread_mutex_unlock(&mutex);
    }

    double result = elapsed(CLOCK_MONOTONIC, start);

    pthread_mutex_destroy(&mutex);

    return result;
}

// STAGE 2: thread creation performance test

// does nothing
void *foo(void *) { return NULL; }

// TODO: create S2_ITERS new threads executing foo()
double thread_creation_bench()
{
    double start = now(CLOCK_MONOTONIC);

    pthread_attr_t attrs;
    pthread_attr_init(&attrs);
    pthread_attr_setdetachstate(&attrs, PTHREAD_CREATE_DETACHED); // system sam posprzata po nich zasoby
    pthread_t threads[S2_ITERS];

    for (int i = 0; i < S2_ITERS; i++)
        if (pthread_create(&threads[i], &attrs, foo, NULL))
            return -1.0; // zwykle sie tak nie robi
                         // ale zwrocmy wartosc ujemna, zeby bylo wiadomo, ze blad

    double result = elapsed(CLOCK_MONOTONIC, start);
    // trzeba zniszczyc atrybuty
    pthread_attr_destroy(&attrs);

    return result;
}

int main()
{
    // STAGE 1
    const double baseline = baseline_bench(), with_mutex = mutex_bench();
    printf("incrementing without mutex took %.2lfs\n", baseline);
    printf("incrementing with mutex took %.2lfs\n", with_mutex);
    printf("base increment perf: %.2lfns/it\n", baseline * 1000000000 / S1_ITERS);
    printf("mutex lock/unlock perf: %.2lfns/it\n", (with_mutex - baseline) * 1000000000 / S1_ITERS);

    // STAGE 2
    const double creation = thread_creation_bench();
    printf("creating threads took %.2lfs\n", creation);
    printf("pthread_create perf: %.2lfus/it\n", creation * 1000000 / S2_ITERS);
}
