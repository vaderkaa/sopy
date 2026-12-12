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

// Wspolne dane i mutexy w jednej strukturze (zamiast przekazywac po 6 osobnych wskaznikow)
typedef struct shared_state
{
    int quit_flag; // 0 = dzialamy, 1 = koniec (zamiast bool, jak sugeruje tutorial)
    pthread_mutex_t quit_mtx;
    // [ZMIEN] Dodaj dane wspoldzielone (np. tablice, licznik) oraz ich mutex
} shared_state_t;

typedef struct sig_args
{
    pthread_t tid;
    unsigned int seed;
    sigset_t *mask;
    shared_state_t *shared;
} sig_args_t;

void *signal_handling(void *void_args);

void usage(char *pname)
{
    fprintf(stderr, "Usage: %s ...\n", pname);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    // 1. Blokujemy sygnaly W WATKU GLOWNYM PRZED utworzeniem jakichkolwiek innych watkow!
    // Wszystkie nowe watki odziedzicza te maske (nikt nie dostanie sygnalu "przypadkiem").
    sigset_t old_mask, new_mask;
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGINT);
    sigaddset(&new_mask, SIGQUIT);
    // [ZMIEN] Dodaj inne sygnaly przez sigaddset(&new_mask, SIGUSR1);
    HANDLE_ERR(pthread_sigmask(SIG_BLOCK, &new_mask, &old_mask));

    shared_state_t shared = {
        .quit_flag = 0,
        .quit_mtx = PTHREAD_MUTEX_INITIALIZER,
    };

    srand(time(NULL));
    sig_args_t sargs = {
        .seed = rand(),
        .mask = &new_mask,
        .shared = &shared,
    };

    // 2. Tworzymy dedykowany watek do odbioru sygnalow przez sigwait
    HANDLE_ERR(pthread_create(&sargs.tid, NULL, signal_handling, &sargs));

    // [ZMIEN] Tutaj mozesz utworzyc pozostale watki robocze (tez odziedzicza new_mask)

    // 3. Petla watku glownego
    while (1)
    {
        pthread_mutex_lock(&shared.quit_mtx);
        if (shared.quit_flag)
        {
            pthread_mutex_unlock(&shared.quit_mtx);
            break;
        }
        pthread_mutex_unlock(&shared.quit_mtx);

        // [ZMIEN] Okresowa praca maina (np. wypisanie stanu pod mutexem)
        sleep(1);
    }

    // 4. Sprzatanie po zakonczeniu petli
    HANDLE_ERR(pthread_join(sargs.tid, NULL));
    pthread_mutex_destroy(&shared.quit_mtx);
    HANDLE_ERR(pthread_sigmask(SIG_SETMASK, &old_mask, NULL));
    exit(EXIT_SUCCESS);
}

void *signal_handling(void *void_args)
{
    sig_args_t *args = void_args;
    int signo;

    for (;;)
    {
        // Czeka blokujaco na jeden z zablokowanych sygnalow z maski
        HANDLE_ERR(sigwait(args->mask, &signo));

        switch (signo)
        {
        case SIGINT:
            // [ZMIEN] Reakcja na pierwszy sygnal (pamietaj o mutexie i rand_r(&args->seed))
            break;

        case SIGQUIT:
            pthread_mutex_lock(&args->shared->quit_mtx);
            args->shared->quit_flag = 1;
            pthread_mutex_unlock(&args->shared->quit_mtx);
            return NULL; // Konczy watek sygnalowy, zeby main mogl zrobic pthread_join

        default:
            fprintf(stderr, "Unexpected signal %d\n", signo);
            exit(EXIT_FAILURE);
        }
    }
    return NULL;
}