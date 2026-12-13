#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <signal.h>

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

void msleep(UINT milisec)
{
    time_t sec = (int)(milisec / 1000);
    milisec = milisec - (sec * 1000);
    timespec_t req = {0};
    req.tv_sec = sec;
    req.tv_nsec = milisec * 1000000L;
    if (nanosleep(&req, &req))
        ERR("nanosleep");
}

typedef struct shared
{
    int licznik;
    pthread_mutex_t licznik_mtx;

    int sprawdzenia;
    pthread_mutex_t sprawdzenia_mtx;

    int quit_flag;
    pthread_mutex_t quit_mtx;
} shared_t;

typedef struct targs
{
    pthread_t tid;
    unsigned int seed;
    int id;

    int mnoznik;
    shared_t *shared;
} targs_t;

typedef struct sig_args
{
    pthread_t tid;
    sigset_t *mask;
    shared_t *shared;
} sig_args_t;

void *signal_handling(void *void_args);

void *thread_work(void *void_ptr);

void create_threads(int thread_count, targs_t **targs_ptr, shared_t *shared)
{
    *targs_ptr = malloc(sizeof(targs_t) * thread_count);
    if (*targs_ptr == NULL)
        ERR("malloc");

    targs_t *targs = *targs_ptr;

    srand(time(NULL));
    for (int i = 0; i < thread_count; i++)
    {
        targs[i].seed = rand();
        targs[i].id = i;
        targs[i].shared = shared;

        HANDLE_ERR(pthread_create(&(targs[i].tid), NULL, thread_work, &targs[i]));
    }
}

void usage(char *pname)
{
    fprintf(stderr, "Usage: %s [num_threads > 0]\n", pname);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv)
{
    if (argc != 2)
        usage(argv[0]);

    int thread_count = atoi(argv[1]);
    if (thread_count <= 0)
        usage(argv[0]);

    // najpierw maska, zeby wszystkie watki ja odziedziczyly
    sigset_t old_mask, new_mask;
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGINT);
    HANDLE_ERR(pthread_sigmask(SIG_BLOCK, &new_mask, &old_mask));

    shared_t shared = {
        .licznik = 1,
        .licznik_mtx = PTHREAD_MUTEX_INITIALIZER,

        .sprawdzenia = 0,
        .sprawdzenia_mtx = PTHREAD_MUTEX_INITIALIZER,

        .quit_flag = 0,
        .quit_mtx = PTHREAD_MUTEX_INITIALIZER,
    };

    sig_args_t sargs = {
        .mask = &new_mask,
        .shared = &shared,
    };

    HANDLE_ERR(pthread_create(&sargs.tid, NULL, signal_handling, &sargs));

    targs_t *targs;
    create_threads(thread_count, &targs, &shared);

    int quit = 0;

    while (1)
    {
        msleep(100);

        pthread_mutex_lock(&shared.quit_mtx);
        quit = shared.quit_flag;
        pthread_mutex_unlock(&shared.quit_mtx);

        if (quit == 1)
            break;

        pthread_mutex_lock(&shared.sprawdzenia_mtx);
        if (shared.sprawdzenia == thread_count)
        {
            pthread_mutex_lock(&shared.licznik_mtx);
            shared.licznik++;
            shared.sprawdzenia = 0;
            pthread_mutex_unlock(&shared.licznik_mtx);
        }
        pthread_mutex_unlock(&shared.sprawdzenia_mtx);
    }

    for (int i = 0; i < thread_count; i++)
        HANDLE_ERR(pthread_join(targs[i].tid, NULL));

    // TO TEZ MUSZE ZJOINOWAC!!!
    HANDLE_ERR(pthread_join(sargs.tid, NULL));

    pthread_mutex_destroy(&shared.licznik_mtx);
    pthread_mutex_destroy(&shared.sprawdzenia_mtx);
    pthread_mutex_destroy(&shared.quit_mtx);

    free(targs);

    HANDLE_ERR(pthread_sigmask(SIG_SETMASK, &old_mask, NULL));

    exit(EXIT_SUCCESS);
}

void *thread_work(void *void_ptr)
{
    targs_t *args = void_ptr;

    // ETAP 1
    // printf("[Thread %d] *\n", args->id);

    args->mnoznik = rand_r(&args->seed) % 99 + 2;

    // ETAP 2
    // printf("[Thread %d] %d\n", args->id, args->mnoznik);

    int old_licznik = 0;
    int new_licznik = 0;

    int quit = 0;

    while (1)
    {
        // to musi byc zarowno tutaj jak i w main
        pthread_mutex_lock(&args->shared->quit_mtx);
        quit = args->shared->quit_flag;
        pthread_mutex_unlock(&args->shared->quit_mtx);

        if (quit == 1)
            break;

        pthread_mutex_lock(&args->shared->licznik_mtx);
        new_licznik = args->shared->licznik;
        pthread_mutex_unlock(&args->shared->licznik_mtx);

        if (new_licznik > old_licznik)
        {
            if (new_licznik % args->mnoznik == 0)
                printf("[Thread %d] %d jest podzielne przez %d\n", args->id, new_licznik, args->mnoznik);

            old_licznik = new_licznik;

            pthread_mutex_lock(&args->shared->sprawdzenia_mtx);
            args->shared->sprawdzenia++;
            pthread_mutex_unlock(&args->shared->sprawdzenia_mtx);
        }
    }

    return NULL;
}

void *signal_handling(void *void_args)
{
    sig_args_t *args = void_args;
    int signo;

    for (;;)
    {
        HANDLE_ERR(sigwait(args->mask, &signo));

        switch (signo)
        {
        case SIGINT:
            pthread_mutex_lock(&args->shared->quit_mtx);
            args->shared->quit_flag = 1;
            pthread_mutex_unlock(&args->shared->quit_mtx);
            return NULL; // konczy watek sygnalowy, zeby main mogl zrobic pthread_join

        default:
            fprintf(stderr, "Unexpected signal %d\n", signo);
            exit(EXIT_FAILURE);
        }
    }

    return NULL;
}