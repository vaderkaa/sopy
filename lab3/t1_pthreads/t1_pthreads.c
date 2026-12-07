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
// \ skleja linijke z nastepna
// # zmienia argument na zwykly napis

// pthread_create przyjmuje funkcje wykonywana przez watek oraz jej argumenty w postaci tylko jednego wskaznika void*
// wiec musze spakowac te argumenty do jednej struktury i ja przekazac
typedef struct targs
{
    pthread_t tid;     // zapisanie ID watku
    unsigned int seed; // ziarno startowe, inne dla kazdego watku
    int samples_count; // liczba losowan dla kazdego watku
} targs_t;

void *pi_estimation(void *args);

void usage(char *pname)
{
    fprintf(stderr, "Usage: %s [num_threads > 0] [num_samples > 0]\n", pname);
    exit(EXIT_FAILURE);
}

// przekazuje adres zmiennej, ktora ma typ targs_t*, wiec dopisuje tutaj druga gwiazdke
void create_threads(int thread_count, int samples_count, targs_t **estimations)
{
    *estimations = malloc(sizeof(targs_t) * thread_count);
    if (*estimations == NULL)
        ERR("malloc");

    // przepisanie, zeby w petli nie bylo pojebanych gwiazdek
    targs_t *targs = *estimations;

    srand(time(NULL));
    for (int i = 0; i < thread_count; i++)
    {
        // targs[i] to juz nie jest wskaznik, tylko konkretna struktura z tablicy, wiec daje kropke
        targs[i].seed = rand();
        targs[i].samples_count = samples_count;

        // podaje ADRES pola tid w strukturze, zeby create moglo tam wpisac nowe ID
        // przekazuje adres struktury, zeby funkcja pi_estimation wiedziala, gdzie leza dane
        HANDLE_ERR(pthread_create(&(targs[i].tid), NULL, pi_estimation, &targs[i]));
    }
}

int main(int argc, char **argv)
{
    if (argc != 3)
        usage(argv[0]);

    int thread_count = atoi(argv[1]); // zamienia tekst na liczbe calkowita
    int samples_count = atoi(argv[2]);

    if (thread_count <= 0 || samples_count <= 0)
        usage(argv[0]);

    targs_t *estimations; // wskaznik na pierwszy element tablicy struktur
    // bedziemy wiedziec ile potrzebujemy watkow dopiero w trakcie trwania programu, wiec zaalokujemy pamiec dynamicznie
    create_threads(thread_count, samples_count, &estimations);
    // przekazuje adres, zeby mozna bylo go zmieniac, czyli zaalokowac cos pod estimations malloc

    int *subresult = NULL; // wskaznik na wynik pojedynczego watku
    int cumulative_result = 0;
    for (int i = 0; i < thread_count; i++)
    {
        // watek konczy dzialanie i zwraca wskaznik void*, czyli adres pamieci, w ktorej funkcja zapisala swoj wynik
        // join ma zmienic wartosc zmiennej subresult, wpisujac do niej adres zwrocony przez watek, wiec podaje ADRES subresult
        // rzutowanie na void** traktuje adres wskaznika int* jako ogolny void**, zeby join byl zadowolony
        HANDLE_ERR(pthread_join(estimations[i].tid, (void **)&subresult));

        if (subresult != NULL) // w tym programie akurat nie bedzie null
        {
            cumulative_result += *subresult;
            free(subresult); // usuwam zawartosc pod subresult, ale sam wskaznik zostaje
            // zwalniam subresult, czyli pamiec zaalokowana przez funkcje pi_estimation
            // jesli dodam pole w strukturze double result, to nie musze zwalniac, bo wszystko sie zwolni przy free(estimations)
            // wtedy w funkcji watku nic nie alokuje i robie return NULL
        }
    }

    // laczna suma wynikow ze wszystkich watkow / liczba watkow
    const double sum_avg = (double)cumulative_result / (double)thread_count;
    const double pi_estimate = (2.0 * (double)samples_count) / (sum_avg * sum_avg); // to jest ze wzoru po prostu
    printf("Estimated value of PI is %f\n", pi_estimate);

    free(estimations); // zwalniam tablice zaalokowana w funkcji create_threads
}

void *pi_estimation(void *void_ptr) // nie bede zmieniac struktury, po prostu chce tam zajrzec, wiec pojedynczy wskaznik
{
    // odzyskujemy typ wskaznika na nasza strukture
    targs_t *args = void_ptr;
    int *result = malloc(sizeof(int)); // tu bedzie wynik, funkcja zwraca void*, wiec dajemy wskaznik i alokujemy
    // trzeba zaalokowac pamiec na stercie, bo w momencie return caly stos watku znika
    if (result == NULL)
        ERR("malloc");

    int inner_count = 0;
    for (int i = 0; i < args->samples_count; i++)
    {
        inner_count += (rand_r(&args->seed) > RAND_MAX / 2) ? 1 : -1;
        // rand_r odczytuje seed, a nastepnie losuje nowa liczbe i nadpisuje ten seed nowa wartoscia
    }

    *result = abs(inner_count);

    return result; // to odbierze join
}