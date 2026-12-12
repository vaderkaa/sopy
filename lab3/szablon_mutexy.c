#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define ARRAY_SIZE 10 // [ZMIEN] Jesli uzywasz tablicy mutexow/danych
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

// Wszystko, co wspoldzielone (dane + pilnujace ich mutexy), trzymamy w jednej strukturze.
// UWAGA: Nigdy nie kopiujemy struktury z mutexami - watkom przekazujemy TYLKO wskaznik!
typedef struct shared_state
{
    int tasks_left;            // [ZMIEN] Przykladowy licznik pracy do zrobienia
    int done_count;            // [ZMIEN] Przykladowy licznik zakonczonych zadan
    pthread_mutex_t tasks_mtx; // Mutex dla pojedynczej zmiennej
    pthread_mutex_t done_mtx;  // Mutex dla drugiego licznika

    // Opcjonalnie: tablica danych i odpowiadajaca jej tablica mutexow
    int data[ARRAY_SIZE];
    pthread_mutex_t data_mtx[ARRAY_SIZE];
} shared_state_t;

typedef struct targs
{
    pthread_t tid;
    unsigned int seed;
    int id;
    shared_state_t *shared; // Wskaznik na wspolna strukture
    // [ZMIEN] Prywatne pola pojedynczego watku (np. lokalny licznik)
} targs_t;

void *thread_work(void *void_ptr);

void usage(char *pname)
{
    fprintf(stderr, "Usage: %s [num_threads > 0] [num_tasks > 0]\n", pname);
    exit(EXIT_FAILURE);
}

void create_threads(int thread_count, targs_t **targs_ptr, shared_state_t *shared)
{
    *targs_ptr = malloc(sizeof(targs_t) * thread_count);
    if (*targs_ptr == NULL)
        ERR("malloc");

    targs_t *targs = *targs_ptr;

    // --- WARIANT A: Watki DETACHED (nie uzywamy pthread_join) ---
    pthread_attr_t attr;
    HANDLE_ERR(pthread_attr_init(&attr));
    HANDLE_ERR(pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED));

    srand(time(NULL)); // srand() TYLKO przed startem watkow
    for (int i = 0; i < thread_count; i++)
    {
        targs[i].seed = rand();
        targs[i].id = i;
        targs[i].shared = shared;

        // Dla watkow JOINABLE (z pthread_join) podaj NULL zamiast &attr i usun obsluge attr
        HANDLE_ERR(pthread_create(&(targs[i].tid), &attr, thread_work, &targs[i]));
    }

    HANDLE_ERR(pthread_attr_destroy(&attr));
}

int main(int argc, char **argv)
{
    if (argc != 3)
        usage(argv[0]);

    int thread_count = atoi(argv[1]);
    int total_tasks = atoi(argv[2]);
    if (thread_count <= 0 || total_tasks <= 0)
        usage(argv[0]);

    // Inicjalizacja pojedynczych mutexow statycznym makrem PTHREAD_MUTEX_INITIALIZER
    shared_state_t shared = {
        .tasks_left = total_tasks,
        .done_count = 0,
        .tasks_mtx = PTHREAD_MUTEX_INITIALIZER,
        .done_mtx = PTHREAD_MUTEX_INITIALIZER,
        .data = {0},
    };

    // Inicjalizacja tablicy mutexow (jesli uzywasz tablicy)
    for (int i = 0; i < ARRAY_SIZE; i++)
        HANDLE_ERR(pthread_mutex_init(&shared.data_mtx[i], NULL));

    targs_t *targs;
    create_threads(thread_count, &targs, &shared);

    // --- WARIANT A: Czekanie na koniec pracy watkow detached (okresowe sprawdzanie) ---
    int done = 0;
    while (done < total_tasks)
    {
        sleep(1);
        pthread_mutex_lock(&shared.done_mtx);
        done = shared.done_count;
        pthread_mutex_unlock(&shared.done_mtx);
    }

    // [ZMIEN] Wypisz wyniki koncowe

    // UWAGA dla watkow DETACHED: nie robimy free(targs) ani pthread_mutex_destroy,
    // bo watki moga jeszcze konczyc dzialanie w tle. exit() posprzata caly proces.

    /* --- WARIANT B: Gdybys uzywala zwyklych watkow (NULL w pthread_create) ---
    for (int i = 0; i < thread_count; i++)
        HANDLE_ERR(pthread_join(targs[i].tid, NULL));

    for (int i = 0; i < ARRAY_SIZE; i++)
        pthread_mutex_destroy(&shared.data_mtx[i]);
    pthread_mutex_destroy(&shared.tasks_mtx);
    pthread_mutex_destroy(&shared.done_mtx);
    free(targs);
    */

    exit(EXIT_SUCCESS);
}

void *thread_work(void *void_ptr)
{
    targs_t *args = void_ptr;

    while (1)
    {
        // 1. Pobranie zadania - pamietaj o unlock PRZED break!
        pthread_mutex_lock(&args->shared->tasks_mtx);
        if (args->shared->tasks_left > 0)
        {
            args->shared->tasks_left--;
            pthread_mutex_unlock(&args->shared->tasks_mtx);
        }
        else
        {
            pthread_mutex_unlock(&args->shared->tasks_mtx);
            break;
        }

        // 2. Praca lokalna watku (poza mutexem, zeby nie blokowac innych)
        int idx = rand_r(&args->seed) % ARRAY_SIZE; // W watku TYLKO rand_r()

        // 3. Krotka sekcja krytyczna - aktualizacja wspolnych danych
        pthread_mutex_lock(&args->shared->data_mtx[idx]);
        args->shared->data[idx]++;
        pthread_mutex_unlock(&args->shared->data_mtx[idx]);

        pthread_mutex_lock(&args->shared->done_mtx);
        args->shared->done_count++;
        pthread_mutex_unlock(&args->shared->done_mtx);
    }

    return NULL;
}