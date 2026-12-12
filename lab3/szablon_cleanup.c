#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define ELAPSED(start, end) (((end).tv_sec - (start).tv_sec) + (((end).tv_nsec - (start).tv_nsec) * 1.0e-9))
#define ERR(source) (perror(source), fprintf(stderr, "%s:%d\n", __FILE__, __LINE__), exit(EXIT_FAILURE))
#define HANDLE_ERR(func)                                                             \
    ({                                                                               \
        int __result = func;                                                         \
        if (__result)                                                                \
        {                                                                            \
            fprintf(stderr, #func);                                                  \
            fprintf(stderr, ": %s %s:%d\n", strerror(__result), __FILE__, __LINE__); \
            exit(EXIT_FAILURE);                                                      \
        }                                                                            \
    })

typedef unsigned int UINT;
typedef struct timespec timespec_t;

typedef struct shared_state
{
    int active_workers;        // [ZMIEN] Wspoldzielone dane
    pthread_mutex_t state_mtx; // Mutex chroniacy dane wspoldzielone
} shared_state_t;

typedef struct targs
{
    pthread_t tid;
    unsigned int seed;
    int id;
    int canceled; // Flaga dla maina (0 = aktywny, 1 = juz anulowany)
    shared_state_t *shared;
} targs_t;

void *worker_thread(void *void_ptr);
void cleanup_handler(void *void_arg);
void msleep(UINT milisec);

void usage(char *pname)
{
    fprintf(stderr, "Usage: %s [num_threads > 0]\n", pname);
    exit(EXIT_FAILURE);
}

void msleep(UINT milisec)
{
    time_t sec = (time_t)(milisec / 1000);
    milisec = milisec - (sec * 1000);
    timespec_t req = {0};
    req.tv_sec = sec;
    req.tv_nsec = milisec * 1000000L;
    // nanosleep jest punktem anulowania (cancellation point) - tutaj watek przerwie prace po pthread_cancel
    if (nanosleep(&req, &req))
        ERR("nanosleep");
}

// Funkcja sprzatajaca wywolywana automatycznie przy pthread_cancel / pthread_exit
// oraz recznie przy pthread_cleanup_pop(1)
void cleanup_handler(void *void_arg)
{
    targs_t *args = void_arg;

    // [ZMIEN] Odblokuj mutex, zwolnij pamiec albo zmniejsz licznik, np.:
    pthread_mutex_lock(&args->shared->state_mtx);
    args->shared->active_workers--;
    pthread_mutex_unlock(&args->shared->state_mtx);
}

int main(int argc, char **argv)
{
    if (argc != 2)
        usage(argv[0]);

    int thread_count = atoi(argv[1]);
    if (thread_count <= 0)
        usage(argv[0]);

    shared_state_t shared = {
        .active_workers = 0,
        .state_mtx = PTHREAD_MUTEX_INITIALIZER,
    };

    targs_t *targs = malloc(sizeof(targs_t) * thread_count);
    if (targs == NULL)
        ERR("malloc");

    srand(time(NULL));
    for (int i = 0; i < thread_count; i++)
    {
        targs[i].seed = rand();
        targs[i].id = i;
        targs[i].canceled = 0;
        targs[i].shared = &shared;
        HANDLE_ERR(pthread_create(&targs[i].tid, NULL, worker_thread, &targs[i]));
    }

    // --- PRZYKLAD: Anulowanie watkow przez okreslony czas (np. 4.0 sekundy) ---
    timespec_t start, current;
    if (clock_gettime(CLOCK_REALTIME, &start))
        ERR("clock_gettime");

    int remaining = thread_count;
    do
    {
        msleep(rand() % 201 + 100); // [ZMIEN] Odstep miedzy anulowaniami (tu: 100-300 ms)

        if (remaining > 0)
        {
            // Losowanie k-tego aktywnego watku (bez wiszenia w nieskonczonej petli przy malej liczbie zywych)
            int target = rand() % remaining;
            int active_idx = -1;
            for (int i = 0; i < thread_count; i++)
            {
                if (!targs[i].canceled)
                {
                    active_idx++;
                    if (active_idx == target)
                    {
                        HANDLE_ERR(pthread_cancel(targs[i].tid));
                        targs[i].canceled = 1;
                        remaining--;
                        break;
                    }
                }
            }
        }

        if (clock_gettime(CLOCK_REALTIME, &current))
            ERR("clock_gettime");
    } while (ELAPSED(start, current) < 4.0); // [ZMIEN] Czas trwania petli

    // --- Czekanie na zakonczenie (zwykle lub przez anulowanie) ---
    int canceled_total = 0;
    void *retval = NULL;
    for (int i = 0; i < thread_count; i++)
    {
        HANDLE_ERR(pthread_join(targs[i].tid, &retval));
        if (retval == PTHREAD_CANCELED)
            canceled_total++;
    }

    printf("Canceled: %d, Finished normally: %d\n", canceled_total, thread_count - canceled_total);

    pthread_mutex_destroy(&shared.state_mtx);
    free(targs);
    exit(EXIT_SUCCESS);
}

void *worker_thread(void *void_ptr)
{
    targs_t *args = void_ptr;

    // Domyslny tryb: anulowanie nastepuje dopiero na najblizszym cancellation point (np. nanosleep, read, write)
    HANDLE_ERR(pthread_setcanceltype(PTHREAD_CANCEL_DEFERRED, NULL));

    pthread_mutex_lock(&args->shared->state_mtx);
    args->shared->active_workers++;
    pthread_mutex_unlock(&args->shared->state_mtx);

    // UWAGA: pthread_cleanup_push i pthread_cleanup_pop to makra otwierajace i zamykajace blok { }
    // Musza byc zawsze sparowane w tym samym bloku kodu!
    pthread_cleanup_push(cleanup_handler, args);

    // [ZMIEN] Praca watku z punktem anulowania w srodku
    msleep(1000);

    // Argument 1: zdejmuje handler ze stosu I go wywoluje (jakby nastapilo wyjscie)
    // Argument 0: tylko zdejmuje handler ze stosu BEZ wywolywania go
    pthread_cleanup_pop(1);

    return NULL;
}