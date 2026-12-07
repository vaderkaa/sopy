#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define BIN_COUNT 11
#define NEXT_DOUBLE(seedptr) ((double)rand_r(seedptr) / (double)RAND_MAX)
// losuje liczbe z przedzialu od 0.0 do 1.0 dla danego ziarna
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

typedef struct shared_state // wszystko, co ma byc wspoldzielone miedzy watkami w jednej strukturze
{
    int balls_waiting; // liczba kulek, ktore jeszcze czekaja na zrzucenie (na poczatku n)
    // sluzy watkom na wejsciu, zeby wiedziec, czy brac kolejna kulke, czy konczyc prace
    int bins[BIN_COUNT]; // ile kulek wpadlo do danego z 11 pojemnikow
    int balls_thrown;    // liczba kulek, ktore juz spadly (balls_waiting jeszcze leci)
    // dluzy watkowi main na wyjsciu, jako potwierdzenie, ze wszystkie kulki juz sa w pojemnikach
    pthread_mutex_t bins_mtx[BIN_COUNT]; // tablica 11 klodek, kazda dla jednego pojemnika
    pthread_mutex_t balls_waiting_mtx;   // pilnuje, zeby dwa watki nie zabraly tej samej kulki na raz z balls_waiting
    pthread_mutex_t balls_thrown_mtx;    // pilnuje, zeby dwa watki nie zgubily zadnej kulki i zeby main odczytywal swieza wartosc
} shared_state_t;

typedef struct thrower_args
{
    pthread_t tid;          // identyfikator watku
    unsigned int seed;      // prywatne ziarno dla kazdego watku
    shared_state_t *shared; // wskaznik do wspolnej struktury (tej wyzej)
    int balls_thrown;       // licznik rzutow dla tego watku
} thrower_args_t;

void make_throwers(thrower_args_t **args_ptr, int num_throwers, shared_state_t *shared); // fabryka watkow
void *throwing_func(void *args);                                                         // petla pracy dla pojedynczego watku
int throw_ball(unsigned int *seedptr);                                                   // liczy, do ktorego pojemnika wpadnie ta jedna kulka

void usage(char *pname)
{
    fprintf(stderr, "Usage: %s [num_balls>0] [num_throwers>0]\n", pname);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv)
{
    int balls_count, throwers_count;
    if (argc != 3)
        usage(argv[0]);

    balls_count = atoi(argv[1]);
    throwers_count = atoi(argv[2]);

    if (balls_count <= 0 || throwers_count <= 0)
        usage(argv[0]);

    shared_state_t shared = {
        // dzieki kropkom mozna podawac pola w dowolnej kolejnosci i nie trzeba wszystkich na raz
        .balls_waiting = balls_count,
        .balls_thrown = 0,
        .balls_waiting_mtx = PTHREAD_MUTEX_INITIALIZER,
        .balls_thrown_mtx = PTHREAD_MUTEX_INITIALIZER,
        .bins = {0}, // wyzerowanie calej tablicy
    };

    int balls_thrown = shared.balls_thrown;

    // inicjalizacja mutexow pthread_mutex_t bins_mtx[BIN_COUNT]
    for (int i = 0; i < BIN_COUNT; i++)
        HANDLE_ERR(pthread_mutex_init(&shared.bins_mtx[i], NULL));

    thrower_args_t *args; // w tym miejscu tworzy tablice watkow
    make_throwers(&args, throwers_count, &shared);

    while (balls_thrown < balls_count)
    {
        sleep(1); // usypia TYLKO maina na sekunde
        pthread_mutex_lock(&shared.balls_thrown_mtx);
        balls_thrown = shared.balls_thrown; // podglada sobie pilki
        pthread_mutex_unlock(&shared.balls_thrown_mtx);
    }

    int final_balls_count = 0;
    double mean_val = 0.0;
    for (int i = 0; i < BIN_COUNT; i++)
    {
        final_balls_count += shared.bins[i];
        mean_val += shared.bins[i] * i;
    }
    mean_val = mean_val / final_balls_count;

    printf("Bins count:\n");
    for (int i = 0; i < BIN_COUNT; i++)
        printf("%d\t", shared.bins[i]);
    printf("\nTotal balls count : %d\nMean value: %f\n", final_balls_count, mean_val);
    // for (int i = 0; i < BIN_COUNT; i++) pthread_mutex_destroy(&mxBins[i]);
    // free(args);
    // The resources used by detached threads cannod be freed as we are not sure if they are running yet
    // mogloby sie cos zjebac, a my mamy watki detached, wiec przy exit wszystkie watki same zostana zabite i posprzatane
    // jesli tworze watki jako joinable i czekam na nie w petli z join, to po petli musze posprzatac free + pthread_mutex_destroy

    // wypisanie ile kulek rzucil kazdy watek
    printf("Throws per thread:\n");
    for (int i = 0; i < throwers_count; i++)
        printf("Thread %d: %d\n", i, args[i].balls_thrown);
    exit(EXIT_SUCCESS);
}

// dwie gwiazdki, bo przekazuje adres wskaznika, zeby zmienic pod nim wartosc, zeby wskazywal na nowa tablice
// przekazuje adres shared, zeby kazdy watek dostal wskaznik prowadzacy do tej samej zmiennej shared
// poza tym, nie wolno kopiowac mutexow, a pod shared sa mutexy, wiec nie mozna stworzyc kopii shared
void make_throwers(thrower_args_t **args_ptr, int throwers_count, shared_state_t *shared)
{
    *args_ptr = malloc(sizeof(thrower_args_t) * throwers_count);
    thrower_args_t *args = *args_ptr; // przepisujemy to sobie do zmiennej lokalnej, zeby nie robic balaganu z dwoma gwiazdkami
    if (args == NULL)
        ERR("malloc");

    pthread_attr_t attr;

    // robimy watki detached, ktore same po sobie posprzataja
    HANDLE_ERR(pthread_attr_init(&attr));
    HANDLE_ERR(pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED));

    srand(time(NULL));
    for (int i = 0; i < throwers_count; i++)
    {
        args[i].seed = rand();
        args[i].shared = shared;
        args[i].balls_thrown = 0; // zerujemy licznik przed startem watku
        HANDLE_ERR(pthread_create(&args[i].tid, &attr, throwing_func, &args[i]));
        // pthread_create wymaga jako ostatni argument void*, wiec przekazuje adres
    }

    pthread_attr_destroy(&attr);
}

void *throwing_func(void *void_args)
{
    thrower_args_t *args = void_args; // odzyskujemy typ
    while (1)
    {
        pthread_mutex_lock(&args->shared->balls_waiting_mtx);
        // przekazuje adres mutexa w pamieci, bo pole balls_waiting_mtx jest typu pthread_mutex_t, ale nie jest wskaznikiem
        if (args->shared->balls_waiting > 0)
        {
            args->shared->balls_waiting--;
            pthread_mutex_unlock(&args->shared->balls_waiting_mtx);
        }
        else
        {
            pthread_mutex_unlock(&args->shared->balls_waiting_mtx);
            break;
        }

        int binno = throw_ball(&args->seed);
        args->balls_thrown++;                               // podbijamy licznik rzuconych kulek
        pthread_mutex_lock(&args->shared->bins_mtx[binno]); // lockuje ta przegrodke, gdzie spadla kulka
        args->shared->bins[binno]++;
        pthread_mutex_unlock(&args->shared->bins_mtx[binno]);
        pthread_mutex_lock(&args->shared->balls_thrown_mtx);
        args->shared->balls_thrown++;
        pthread_mutex_unlock(&args->shared->balls_thrown_mtx);
    }
    return NULL; // MUSI cos zwrocic, wiec zwraca gowno
}

// returns # of bin where ball has landed
int throw_ball(unsigned int *seedptr) // przekazuje adres seeda, zeby rand_r w NEXT_DOUBLE MOGL GO ZMIENIC
{
    int result = 0;
    for (int i = 0; i < BIN_COUNT - 1; i++) // petla idzie 10 razy, bo jak sie odbije 10 razy w prawo to wyladuje w 10 koszyku
        if (NEXT_DOUBLE(seedptr) > 0.5)
            result++;
    return result;
}