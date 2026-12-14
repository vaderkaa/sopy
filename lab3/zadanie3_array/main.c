#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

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

void usage(char *pname)
{
    fprintf(stderr, "Usage: %s ...\n", pname);
    exit(EXIT_FAILURE);
}

typedef struct shared shared_t;

typedef struct swap_args
{
    int a;
    int b;
    int slot;
    shared_t *shared;
} swap_args_t;

typedef struct shared
{
    int n;
    int p;
    int *tab;
    pthread_mutex_t *tab_mtx;

    int active;
    pthread_mutex_t active_mtx;

    pthread_t tids[16];
    int slot_state[16]; // 0 = wolny, 1 = pracuje, 2 = skonczyl (do zjoinowania)
    swap_args_t swap_args[16];
} shared_t;

typedef struct sig_args
{
    pthread_t tid;
    unsigned int seed;
    sigset_t *mask;
    shared_t *shared;
} sig_args_t;

void *signal_handling(void *void_args);

void swap(int *a, int *b)
{
    int temp = *a;
    *a = *b;
    *b = temp;
}

void *thread_print(void *void_ptr);

void *thread_swap(void *void_ptr);

int main(int argc, char **argv)
{
    if (argc != 3)
        usage(argv[0]);

    int n = atoi(argv[1]);
    int p = atoi(argv[2]);

    if (n < 8 || n > 256 || p < 1 || p > 16)
        usage(argv[0]);

    int *tab = malloc(sizeof(int) * n);
    if (tab == NULL)
        ERR("malloc");
    for (int i = 0; i < n; i++)
        tab[i] = i;

    pthread_mutex_t *tab_mtx = malloc(sizeof(pthread_mutex_t) * n);
    if (tab_mtx == NULL)
        ERR("malloc");
    for (int i = 0; i < n; i++)
        pthread_mutex_init(&tab_mtx[i], NULL);

    shared_t shared = {
        .n = n,
        .p = p,
        .tab = tab,
        .tab_mtx = tab_mtx,

        .active = 0,
        .active_mtx = PTHREAD_MUTEX_INITIALIZER,

        .slot_state = {0},
    };

    sigset_t old_mask, new_mask;
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGUSR1);
    sigaddset(&new_mask, SIGUSR2);
    sigaddset(&new_mask, SIGINT);

    HANDLE_ERR(pthread_sigmask(SIG_BLOCK, &new_mask, &old_mask));

    srand(time(NULL));
    sig_args_t sargs = {
        .seed = rand(),
        .mask = &new_mask,
        .shared = &shared,
    };

    HANDLE_ERR(pthread_create(&sargs.tid, NULL, signal_handling, &sargs));

    // JOINOWANIE
    HANDLE_ERR(pthread_join(sargs.tid, NULL));
    for (int i = 0; i < shared.p; i++)
    {
        if (shared.slot_state[i] != 0)
            pthread_join(shared.tids[i], NULL);
    }

    // upewnienie sie, ze zaden watek detached nie dziala w tle, zeby moc zrobic free
    while (1)
    {
        pthread_mutex_lock(&shared.active_mtx);
        int left = shared.active;
        pthread_mutex_unlock(&shared.active_mtx);

        if (left == 0)
            break;

        msleep(5);
    }

    // SPRZATANIE
    for (int i = 0; i < n; i++)
        pthread_mutex_destroy(&tab_mtx[i]);
    pthread_mutex_destroy(&shared.active_mtx);

    free(tab_mtx);
    free(tab);

    HANDLE_ERR(pthread_sigmask(SIG_SETMASK, &old_mask, NULL));

    return EXIT_SUCCESS;
}

void *signal_handling(void *void_args)
{
    sig_args_t *args = void_args;
    int signo;
    int a;
    int b;
    pthread_attr_t attr;
    pthread_t tid;
    int slot;

    for (;;)
    {
        HANDLE_ERR(sigwait(args->mask, &signo));

        switch (signo)
        {
        case SIGUSR1:
            do
            {
                a = rand_r(&args->seed) % args->shared->n;
                b = rand_r(&args->seed) % args->shared->n;
            } while (a == b); /// !!!

            if (a > b)
                swap(&a, &b);

            pthread_mutex_lock(&args->shared->active_mtx);

            if (args->shared->active == args->shared->p)
            {
                pthread_mutex_unlock(&args->shared->active_mtx);
                printf("All thread busy, aborting request...\n");
                continue;
            }

            for (int i = 0; i < args->shared->p; i++)
            {
                if (args->shared->slot_state[i] != 1) // jesli slot jest wolny lub skonczyl prace
                {
                    if (args->shared->slot_state[i] == 2)
                        HANDLE_ERR(pthread_join(args->shared->tids[i], NULL));

                    slot = i;
                    args->shared->swap_args[i].a = a;
                    args->shared->swap_args[i].b = b;
                    args->shared->swap_args[i].shared = args->shared;
                    args->shared->swap_args[i].slot = i;
                    args->shared->slot_state[i] = 1;
                    break;
                }
            }
            HANDLE_ERR(pthread_create(&args->shared->tids[slot], NULL, thread_swap, &args->shared->swap_args[slot]));

            args->shared->active++;
            pthread_mutex_unlock(&args->shared->active_mtx);

            break;

        case SIGUSR2:
            pthread_mutex_lock(&args->shared->active_mtx);

            if (args->shared->active == args->shared->p)
            {
                pthread_mutex_unlock(&args->shared->active_mtx);
                printf("All thread busy, aborting request...\n");
                continue;
            }

            HANDLE_ERR(pthread_attr_init(&attr));
            HANDLE_ERR(pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED));
            HANDLE_ERR(pthread_create(&tid, &attr, thread_print, args->shared));
            HANDLE_ERR(pthread_attr_destroy(&attr));

            args->shared->active++;
            pthread_mutex_unlock(&args->shared->active_mtx);

            break;

        case SIGINT:
            return NULL;

        default:
            fprintf(stderr, "\nUnexpected signal %d\n", signo);
            exit(EXIT_FAILURE);
        }
    }
    return NULL;
}

void *thread_print(void *void_ptr)
{
    shared_t *shared = void_ptr;

    for (int i = 0; i < shared->n; i++)
        pthread_mutex_lock(&shared->tab_mtx[i]);

    for (int i = 0; i < shared->n; i++)
        printf("%d ", shared->tab[i]);
    printf("\n");

    // DEBUG
    // msleep(500);

    for (int i = shared->n - 1; i >= 0; i--)
        pthread_mutex_unlock(&shared->tab_mtx[i]);

    pthread_mutex_lock(&shared->active_mtx);
    shared->active--;
    pthread_mutex_unlock(&shared->active_mtx);

    return NULL;
}

void *thread_swap(void *void_ptr)
{
    swap_args_t *swap_args = void_ptr;

    int a;
    int b;

    a = swap_args->a;
    b = swap_args->b;

    for (int i = 0; i <= (b - a - 1) / 2; i++)
    {
        pthread_mutex_lock(&swap_args->shared->tab_mtx[a + i]);
        pthread_mutex_lock(&swap_args->shared->tab_mtx[b - i]);
        swap(&swap_args->shared->tab[a + i], &swap_args->shared->tab[b - i]);
        pthread_mutex_unlock(&swap_args->shared->tab_mtx[b - i]);
        pthread_mutex_unlock(&swap_args->shared->tab_mtx[a + i]);

        msleep(5);
    }

    // DEBUG
    // printf("[%d, %d]: ", a, b);
    // for (int i = 0; i < n; i++)
    //     printf("%d ", shared.tab[i]);
    // printf("\n");

    pthread_mutex_lock(&swap_args->shared->active_mtx);
    swap_args->shared->slot_state[swap_args->slot] = 2;
    swap_args->shared->active--;
    pthread_mutex_unlock(&swap_args->shared->active_mtx);

    return NULL;
}