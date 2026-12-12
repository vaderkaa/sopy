#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

typedef struct targs
{
    pthread_t tid;
    unsigned int seed;
    int id;
    // [ZMIEN] Dodaj pola specyficzne dla zadania (np. wynik, wskaznik na mutex/dane wspoldzielone)
} targs_t;

void *thread_work(void *void_ptr);

void usage(char *pname)
{
    fprintf(stderr, "Usage: %s [num_threads > 0]\n", pname);
    exit(EXIT_FAILURE);
}

void create_threads(int thread_count, targs_t **targs_ptr)
{
    *targs_ptr = malloc(sizeof(targs_t) * thread_count);
    if (*targs_ptr == NULL)
        ERR("malloc");

    targs_t *targs = *targs_ptr;

    // srand/rand wolno uzyc TYLKO tutaj (zanim wystartuja watki)
    srand(time(NULL));
    for (int i = 0; i < thread_count; i++)
    {
        targs[i].seed = rand();
        targs[i].id = i;
        // [ZMIEN] Przypisz reszte pol struktury targs[i]

        HANDLE_ERR(pthread_create(&(targs[i].tid), NULL, thread_work, &targs[i]));
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        usage(argv[0]);

    int thread_count = atoi(argv[1]);
    if (thread_count <= 0)
        usage(argv[0]);

    targs_t *targs;
    create_threads(thread_count, &targs);

    // --- WARIANT A: Watek zapisuje wynik w strukturze targs[i] (brak malloc/free) ---
    for (int i = 0; i < thread_count; i++)
    {
        HANDLE_ERR(pthread_join(targs[i].tid, NULL));
        // [ZMIEN] Odczytaj wynik bezposrednio z targs[i]
    }

    /* --- WARIANT B: Watek alokuje wynik na stercie i zwraca przez return result; ---
    int *subresult = NULL;
    int cumulative_result = 0;
    for (int i = 0; i < thread_count; i++)
    {
        HANDLE_ERR(pthread_join(targs[i].tid, (void **)&subresult));
        if (subresult != NULL)
        {
            cumulative_result += *subresult;
            free(subresult); // pamiec zaalokowana w watku trzeba zwolnic po join
        }
    }
    */

    free(targs);
    exit(EXIT_SUCCESS);
}

void *thread_work(void *void_ptr)
{
    targs_t *args = void_ptr;

    // Wewnatrz watku NIGDY nie uzywamy rand(), tylko rand_r z ziarnem ze struktury:
    // int losowa = rand_r(&args->seed);

    // [ZMIEN] Logika watku
    (void)args;

    /* --- WARIANT B (cd.): Alokacja i zwrot wyniku z watku ---
    int *result = malloc(sizeof(int));
    if (result == NULL)
        ERR("malloc");
    *result = 0; // wpisz obliczony wynik
    return result;
    */

    return NULL;
}