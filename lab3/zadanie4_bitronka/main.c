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
#define SWAP(x, y)         \
    do                     \
    {                      \
        typeof(x) __x = x; \
        typeof(y) __y = y; \
        x = __y;           \
        y = __x;           \
    } while (0)

void shuffle(int *shop, int n)
{
    for (int i = n - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        SWAP(shop[i], shop[j]);
    }
}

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
    fprintf(stderr, "Usage: %s [liczba produktow 8 <= n <= 256] [liczba pracownikow 1 <= m <= 16]\n", pname);
    exit(EXIT_FAILURE);
}

typedef struct shared
{
    int produkty;
    int pracownicy;
    int *tab;
    pthread_mutex_t *tab_mtx;

    int quit_flag;
    pthread_mutex_t quit_mtx;

    int active[16];
    int active_count;
    pthread_mutex_t active_mtx;
} shared_t;

typedef struct targs
{
    pthread_t tid;
    int id;
    unsigned int seed;
    shared_t *shared;
} targs_t;

void *thread_worker(void *void_ptr);

void create_threads(int thread_count, targs_t **targs_ptr, shared_t *shared)
{
    *targs_ptr = malloc(sizeof(targs_t) * thread_count);
    if (*targs_ptr == NULL)
        ERR("malloc");

    targs_t *targs = *targs_ptr;

    for (int i = 0; i < thread_count; i++)
    {
        targs[i].id = i;
        targs[i].seed = rand();
        targs[i].shared = shared;

        HANDLE_ERR(pthread_create(&(targs[i].tid), NULL, thread_worker, &targs[i]));
    }
}

typedef struct sig_args
{
    pthread_t tid;
    sigset_t *mask;
    shared_t *shared;

    unsigned int seed;
    targs_t *targs;
} sig_args_t;

void *signal_handling(void *void_args);

typedef struct cleanup_args
{
    targs_t *targs;
    int a;
    int b;
} cleanup_args_t;

void cleanup_handler_a(void *void_arg)
{
    cleanup_args_t *args = void_arg;

    pthread_mutex_unlock(&args->targs->shared->tab_mtx[args->a]);
}

void cleanup_handler_b(void *void_arg)
{
    cleanup_args_t *args = void_arg;

    pthread_mutex_unlock(&args->targs->shared->tab_mtx[args->b]);
}

int main(int argc, char **argv)
{
    if (argc != 3)
        usage(argv[0]);

    int produkty = atoi(argv[1]);
    int pracownicy = atoi(argv[2]);

    if (produkty < 8 || produkty > 256 || pracownicy < 1 || pracownicy > 16)
        usage(argv[0]);

    sigset_t old_mask, new_mask;
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGINT);
    sigaddset(&new_mask, SIGALRM);
    sigaddset(&new_mask, SIGUSR1);
    sigaddset(&new_mask, SIGUSR2);

    HANDLE_ERR(pthread_sigmask(SIG_BLOCK, &new_mask, &old_mask));

    shared_t shared = {
        .produkty = produkty,
        .pracownicy = pracownicy,
        .quit_flag = 0,
        .quit_mtx = PTHREAD_MUTEX_INITIALIZER,
        .active = {0},
        .active_count = pracownicy,
        .active_mtx = PTHREAD_MUTEX_INITIALIZER,
    };

    int *tab = malloc(sizeof(int) * produkty);
    pthread_mutex_t *tab_mtx = malloc(sizeof(pthread_mutex_t) * produkty);
    if (tab == NULL || tab_mtx == NULL)
        ERR("malloc");
    for (int i = 0; i < produkty; i++)
    {
        tab[i] = i + 1;
        HANDLE_ERR(pthread_mutex_init(&tab_mtx[i], NULL));
    }

    shared.tab = tab;
    shared.tab_mtx = tab_mtx;

    srand(time(NULL));
    shuffle(shared.tab, produkty);

    // DEBUG PRZED
    // printf("Przed watkami:\n");
    // for (int i = 0; i < produkty; i++)
    //     printf("[Polka %d] produkt %d\n", i, shared.tab[i]);

    targs_t *targs;
    create_threads(pracownicy, &targs, &shared);

    sig_args_t sargs = {
        .mask = &new_mask,
        .shared = &shared,
        .seed = rand(),
        .targs = targs,
    };

    HANDLE_ERR(pthread_create(&sargs.tid, NULL, signal_handling, &sargs));

    // JOINOWANIE
    HANDLE_ERR(pthread_join(sargs.tid, NULL));
    for (int i = 0; i < pracownicy; i++)
        HANDLE_ERR(pthread_join(targs[i].tid, NULL));

    // DEBUG PO
    // printf("Po watkach:\n");
    // for (int i = 0; i < produkty; i++)
    //     printf("[Polka %d] produkt %d\n", i, shared.tab[i]);

    // SPRZATANIE
    HANDLE_ERR(pthread_mutex_destroy(&shared.quit_mtx));
    HANDLE_ERR(pthread_mutex_destroy(&shared.active_mtx));
    for (int i = 0; i < produkty; i++)
        HANDLE_ERR(pthread_mutex_destroy(&shared.tab_mtx[i]));

    free(tab);
    free(tab_mtx);
    free(targs);

    HANDLE_ERR(pthread_sigmask(SIG_SETMASK, &old_mask, NULL));

    return EXIT_SUCCESS;
}

void *thread_worker(void *void_ptr)
{
    targs_t *args = void_ptr;

    printf("Worker <%d>: Reporting for the night shift!\n", args->id);

    int a;
    int b;
    int stop = 0;

    while (1)
    {
        pthread_mutex_lock(&args->shared->quit_mtx);
        stop = args->shared->quit_flag;
        pthread_mutex_unlock(&args->shared->quit_mtx);

        if (stop == 1)
            break;

        do
        {
            a = rand_r(&args->seed) % args->shared->produkty;
            b = rand_r(&args->seed) % args->shared->produkty;
        } while (a == b);

        if (a > b)
            SWAP(a, b);

        msleep(100); // to jest bezpieczne msleep w razie anulowania

        // DEBUG PO
        // printf("Zamiana indeksow %d z %d:\n", a, b);

        cleanup_args_t cleanup_args = {
            .targs = args,
            .a = a,
            .b = b,
        };

        pthread_mutex_lock(&args->shared->tab_mtx[a]);
        pthread_cleanup_push(cleanup_handler_a, &cleanup_args);

        pthread_mutex_lock(&args->shared->tab_mtx[b]);
        pthread_cleanup_push(cleanup_handler_b, &cleanup_args);

        if (args->shared->tab[a] > args->shared->tab[b])
        {
            SWAP(args->shared->tab[a], args->shared->tab[b]);
            msleep(50);
            // for (int i = 0; i < args->shared->produkty; i++)
            //     printf("[Polka %d] produkt %d\n", i, args->shared->tab[i]);
        }

        pthread_cleanup_pop(1);
        pthread_cleanup_pop(1);
    }

    return NULL;
}

void *signal_handling(void *void_args)
{
    sig_args_t *args = void_args;
    int signo;

    int index;

    alarm(1);

    for (;;)
    {
        HANDLE_ERR(sigwait(args->mask, &signo));

        switch (signo)
        {
        case SIGINT:
            pthread_mutex_lock(&args->shared->quit_mtx);
            args->shared->quit_flag = 1;
            pthread_mutex_unlock(&args->shared->quit_mtx);

            alarm(0);

            return NULL;

        case SIGALRM:
            for (int i = 0; i < args->shared->produkty; i++)
                pthread_mutex_lock(&args->shared->tab_mtx[i]);

            for (int i = 0; i < args->shared->produkty; i++)
                printf("[Polka %d] produkt %d\n", i, args->shared->tab[i]);
            printf("\n");

            for (int i = args->shared->produkty - 1; i >= 0; i--)
                pthread_mutex_unlock(&args->shared->tab_mtx[i]);

            alarm(1);

            break;

        case SIGUSR1:
            for (int i = 0; i < args->shared->produkty; i++)
                pthread_mutex_lock(&args->shared->tab_mtx[i]);

            shuffle(args->shared->tab, args->shared->produkty);

            for (int i = args->shared->produkty - 1; i >= 0; i--)
                pthread_mutex_unlock(&args->shared->tab_mtx[i]);

            break;

        case SIGUSR2:
            pthread_mutex_lock(&args->shared->active_mtx);
            do
            {
                index = rand_r(&args->seed) % args->shared->pracownicy;
            } while (args->shared->active[index] == 1); // 1 oznacza nieaktywny

            HANDLE_ERR(pthread_cancel(args->targs[index].tid));
            args->shared->active[index]++;
            args->shared->active_count--;
            if (args->shared->active_count == 0)
            {
                alarm(0);
                pthread_mutex_unlock(&args->shared->active_mtx);
                return NULL;
            }
            pthread_mutex_unlock(&args->shared->active_mtx);

            break;

        default:
            fprintf(stderr, "Unexpected signal %d\n", signo);
            exit(EXIT_FAILURE);
        }
    }

    return NULL;
}