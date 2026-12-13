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
    fprintf(stderr, "Usage: %s [dlugosc toru > 20] [liczba psow > 2]\n", pname);
    exit(EXIT_FAILURE);
}

typedef struct shared
{
    int dlugosc_toru;
    int liczba_psow;
    int *tor;
    pthread_mutex_t *tor_mtx;
    int ile_dobieglo;
    pthread_mutex_t ile_dobieglo_mtx;
    int najszybsze[3];

    int quit_flag;
    pthread_mutex_t quit_mtx;
} shared_t;

typedef struct targs
{
    pthread_t tid;
    unsigned int seed;
    int id;

    shared_t *shared;
} targs_t;

typedef struct sig_args
{
    pthread_t tid;
    sigset_t *mask;
    shared_t *shared;

    targs_t *targs;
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

typedef struct cleanup_args
{
    shared_t *shared;
    int *pozycja;
} cleanup_args_t;

void cleanup_handler(void *void_arg)
{
    cleanup_args_t *args = void_arg;

    pthread_mutex_lock(&args->shared->tor_mtx[*args->pozycja]);
    args->shared->tor[*args->pozycja]--;
    pthread_mutex_unlock(&args->shared->tor_mtx[*args->pozycja]);
}

int main(int argc, char **argv)
{
    if (argc != 3)
        usage(argv[0]);

    int dlugosc_toru = atoi(argv[1]);
    int liczba_psow = atoi(argv[2]);

    if (dlugosc_toru <= 20 || liczba_psow <= 2)
        usage(argv[0]);

    sigset_t old_mask, new_mask;
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGINT);
    HANDLE_ERR(pthread_sigmask(SIG_BLOCK, &new_mask, &old_mask));

    shared_t shared = {
        .dlugosc_toru = dlugosc_toru,
        .liczba_psow = liczba_psow,
        .ile_dobieglo = 0,
        .ile_dobieglo_mtx = PTHREAD_MUTEX_INITIALIZER,
        .najszybsze = {-1, -1, -1},

        .quit_flag = 0,
        .quit_mtx = PTHREAD_MUTEX_INITIALIZER,
    };

    shared.tor = malloc(sizeof(int) * dlugosc_toru);
    shared.tor_mtx = malloc(sizeof(pthread_mutex_t) * dlugosc_toru);
    if (shared.tor == NULL || shared.tor_mtx == NULL)
        ERR("malloc");
    for (int i = 0; i < dlugosc_toru; i++)
    {
        HANDLE_ERR(pthread_mutex_init(&shared.tor_mtx[i], NULL));
        shared.tor[i] = 0;
    }

    targs_t *targs;
    create_threads(liczba_psow, &targs, &shared);

    sig_args_t sargs = {
        .mask = &new_mask,
        .shared = &shared,
        .targs = targs,
    };

    HANDLE_ERR(pthread_create(&sargs.tid, NULL, signal_handling, &sargs));

    while (1)
    {
        pthread_mutex_lock(&shared.quit_mtx);
        if (shared.quit_flag)
        {
            pthread_mutex_unlock(&shared.quit_mtx);
            printf("\nZawody zostaly przerwane!\n");
            break;
        }
        pthread_mutex_unlock(&shared.quit_mtx);

        for (int i = 0; i < dlugosc_toru; i++)
        {
            pthread_mutex_lock(&shared.tor_mtx[i]);
            printf("Komorka %d: %d\n", i, shared.tor[i]);
            pthread_mutex_unlock(&shared.tor_mtx[i]);
        }

        pthread_mutex_lock(&shared.ile_dobieglo_mtx);
        if (shared.ile_dobieglo == liczba_psow)
        {
            pthread_mutex_unlock(&shared.ile_dobieglo_mtx);
            printf("*1 MIEJSCE* %d\n", shared.najszybsze[0]);
            printf("*2 MIEJSCE* %d\n", shared.najszybsze[1]);
            printf("*3 MIEJSCE* %d\n", shared.najszybsze[2]);
            break;
        }
        pthread_mutex_unlock(&shared.ile_dobieglo_mtx);

        msleep(1000);
    }

    // JOINOWANIE
    pthread_cancel(sargs.tid);
    HANDLE_ERR(pthread_join(sargs.tid, NULL)); // sprzatanie po watku signal handling
    for (int i = 0; i < liczba_psow; i++)
        HANDLE_ERR(pthread_join(targs[i].tid, NULL));

    // SPRZATANIE
    for (int i = 0; i < dlugosc_toru; i++)
        HANDLE_ERR(pthread_mutex_destroy(&shared.tor_mtx[i]));
    HANDLE_ERR(pthread_mutex_destroy(&shared.ile_dobieglo_mtx));
    HANDLE_ERR(pthread_mutex_destroy(&shared.quit_mtx));

    free(shared.tor);
    free(shared.tor_mtx);
    free(targs);

    HANDLE_ERR(pthread_sigmask(SIG_SETMASK, &old_mask, NULL));

    exit(EXIT_SUCCESS);
}

void *thread_work(void *void_ptr)
{
    targs_t *args = void_ptr;

    // ETAP 1
    // int index = rand_r(&args->seed) % args->shared->dlugosc_toru;

    // pthread_mutex_lock(&args->shared->tor_mtx[index]);
    // args->shared->tor[index]++;
    // pthread_mutex_unlock(&args->shared->tor_mtx[index]);

    // printf("[Thread %d] Zwiekszono komorke numer %d\n", args->id, index);

    int pozycja = 0;
    int kierunek = 1;
    pthread_mutex_lock(&args->shared->tor_mtx[0]);
    args->shared->tor[0]++;
    pthread_mutex_unlock(&args->shared->tor_mtx[0]);

    int czas = 0;
    int odleglosc = 0;
    int nowa_pozycja = 0;
    int miejsce = 0;

    cleanup_args_t cargs = {
        .shared = args->shared,
        .pozycja = &pozycja,
    };

    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL);
    pthread_cleanup_push(cleanup_handler, &cargs);

    while (1)
    {
        if (pozycja == args->shared->dlugosc_toru - 1)
        {
            pthread_mutex_lock(&args->shared->tor_mtx[args->shared->dlugosc_toru - 1]);
            args->shared->tor[args->shared->dlugosc_toru - 1] = 0;
            pthread_mutex_unlock(&args->shared->tor_mtx[args->shared->dlugosc_toru - 1]);

            pthread_mutex_lock(&args->shared->ile_dobieglo_mtx);
            args->shared->ile_dobieglo++;
            miejsce = args->shared->ile_dobieglo;
            if (miejsce <= 3)
                args->shared->najszybsze[miejsce - 1] = args->id;
            pthread_mutex_unlock(&args->shared->ile_dobieglo_mtx);

            printf("[Pies %d] Skonczylem wyscig i bylem %d\n", args->id, miejsce);

            break;
        }

        czas = rand_r(&args->seed) % 1321 + 200; // [200, 1520]ms
        // jedyny moment, kiedy pies moze zostac anulowany - gdy grzecznie stoi na swoim polu i spi
        pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL);
        msleep(czas);
        pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL); // blokada anulowania poza snem
        odleglosc = rand_r(&args->seed) % 5 + 1;              // [1, 5]

        nowa_pozycja = pozycja + odleglosc * kierunek;
        if (nowa_pozycja < 0)
        {
            nowa_pozycja = 0;
            kierunek *= -1;
        }
        else if (nowa_pozycja > args->shared->dlugosc_toru - 1)
        {
            nowa_pozycja = args->shared->dlugosc_toru - 1;
            kierunek *= -1;
        }

        pthread_mutex_lock(&args->shared->tor_mtx[nowa_pozycja]);            // LOCK
        if (nowa_pozycja != pozycja && args->shared->tor[nowa_pozycja] != 0) // pies zostaje na swoim miejscu
        {
            pthread_mutex_unlock(&args->shared->tor_mtx[nowa_pozycja]);
            printf("waf waf waf\n");
            continue;
        }

        args->shared->tor[nowa_pozycja]++;
        pthread_mutex_unlock(&args->shared->tor_mtx[nowa_pozycja]); // UNLOCK

        pthread_mutex_lock(&args->shared->tor_mtx[pozycja]);
        args->shared->tor[pozycja]--;
        pthread_mutex_unlock(&args->shared->tor_mtx[pozycja]);

        printf("[Pies %d] Moje nowe miejsce to %d", args->id, nowa_pozycja);
        if (nowa_pozycja == args->shared->dlugosc_toru - 1)
            printf(" i skonczylem wyscig!");
        printf("\n");

        pozycja = nowa_pozycja;
    }

    pthread_cleanup_pop(0); // jesli pies dobiegl, to i tak zamknal wszystko co trzeba bylo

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

            for (int i = 0; i < args->shared->liczba_psow; i++)
                pthread_cancel(args->targs[i].tid);

            return NULL;

        default:
            fprintf(stderr, "Unexpected signal %d\n", signo);
            exit(EXIT_FAILURE);
        }
    }
    return NULL;
}