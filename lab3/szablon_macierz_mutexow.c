#include <pthread.h>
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

// Wszystko, co wspoldzielone (dane + pilnujace ich mutexy), trzymamy w jednej strukturze
// Nigdy nie kopiujemy struktury z mutexami - watkom przekazujemy TYLKO wskaznik!!!
typedef struct shared_state
{
    int rows;
    int cols;
    int **data;                 // [ZMIEN] Typ macierzy danych (np. char**, double**, struct**)
    pthread_mutex_t **data_mtx; // Macierz mutexow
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
    fprintf(stderr, "Usage: %s [num_threads > 0] [rows > 0] [cols > 0]\n", pname);
    exit(EXIT_FAILURE);
}

pthread_mutex_t **create_mutex_matrix(int rows, int cols)
{
    pthread_mutex_t **mtx = malloc(sizeof(pthread_mutex_t *) * rows); // tablica wskaznikow na mutexy
    if (mtx == NULL)
        ERR("malloc");

    for (int i = 0; i < rows; i++)
    {
        mtx[i] = malloc(sizeof(pthread_mutex_t) * cols); // tablica mutexow
        if (mtx[i] == NULL)
            ERR("malloc");

        for (int j = 0; j < cols; j++)
        {
            HANDLE_ERR(pthread_mutex_init(&mtx[i][j], NULL));
        }
    }
    return mtx;
}

void destroy_mutex_matrix(pthread_mutex_t **mtx, int rows, int cols)
{
    for (int i = 0; i < rows; i++)
    {
        for (int j = 0; j < cols; j++)
        {
            HANDLE_ERR(pthread_mutex_destroy(&mtx[i][j]));
        }
        free(mtx[i]); // zwalnia tablice mutexow z tego wiersza
    }
    free(mtx); // zwalnia tablice wskaznikow na mutexy
}

int **create_int_matrix(int rows, int cols)
{
    int **mat = malloc(sizeof(int *) * rows);
    if (mat == NULL)
        ERR("malloc");

    for (int i = 0; i < rows; i++)
    {
        mat[i] = calloc(cols, sizeof(int));
        if (mat[i] == NULL)
            ERR("calloc");
    }
    return mat;
}

void destroy_int_matrix(int **mat, int rows)
{
    for (int i = 0; i < rows; i++)
        free(mat[i]);
    free(mat);
}

void create_threads(int thread_count, targs_t **targs_ptr, shared_state_t *shared)
{
    *targs_ptr = malloc(sizeof(targs_t) * thread_count);
    if (*targs_ptr == NULL)
        ERR("malloc");

    targs_t *targs = *targs_ptr;

    // --- WARIANT B: Watki DETACHED (nie uzywamy pthread_join) ---
    // pthread_attr_t attr;
    // HANDLE_ERR(pthread_attr_init(&attr));
    // HANDLE_ERR(pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED));

    srand(time(NULL)); // srand() TYLKO przed startem watkow
    for (int i = 0; i < thread_count; i++)
    {
        targs[i].seed = rand();
        targs[i].id = i;
        targs[i].shared = shared;

        // Dla watkow DETACHED podaj &attr zamiast NULL i odkomentuj obsluge attr
        HANDLE_ERR(pthread_create(&(targs[i].tid), NULL, thread_work, &targs[i]));
    }

    // HANDLE_ERR(pthread_attr_destroy(&attr));
}

int main(int argc, char **argv)
{
    if (argc != 4)
        usage(argv[0]);

    int thread_count = atoi(argv[1]);
    int rows = atoi(argv[2]);
    int cols = atoi(argv[3]);
    if (thread_count <= 0 || rows <= 0 || cols <= 0)
        usage(argv[0]);

    shared_state_t shared = {
        .rows = rows,
        .cols = cols,
        .data = create_int_matrix(rows, cols),
        .data_mtx = create_mutex_matrix(rows, cols),
    };

    targs_t *targs;
    create_threads(thread_count, &targs, &shared);

    // --- WARIANT A: Watki JOINABLE ---
    for (int i = 0; i < thread_count; i++)
        HANDLE_ERR(pthread_join(targs[i].tid, NULL));

    // [ZMIEN] Wypisz wyniki koncowe
    // Przyklad: wypisanie calej macierzy shared.data
    // for (int i = 0; i < rows; i++)
    // {
    //     for (int j = 0; j < cols; j++)
    //         printf("%d\t", shared.data[i][j]);
    //
    //     printf("\n");
    // }

    destroy_mutex_matrix(shared.data_mtx, rows, cols);
    destroy_int_matrix(shared.data, rows);
    free(targs);

    // --- WARIANT B: Watki DETACHED ---
    // [ZMIEN] Wlasna petla czekajaca na zakonczenie pracy watkow
    // UWAGA: dla watkow DETACHED nie robimy free(targs) ani destroy_mutex_matrix,
    // bo watki moga jeszcze konczyc dzialanie w tle. exit() posprzata caly proces.

    exit(EXIT_SUCCESS);
}

void *thread_work(void *void_ptr)
{
    targs_t *args = void_ptr;

    // 1. Praca lokalna watku (poza mutexem, zeby nie blokowac innych)
    // int r = rand_r(&args->seed) % args->shared->rows; // W watku TYLKO rand_r()
    // int c = rand_r(&args->seed) % args->shared->cols;

    // 2. Krotka sekcja krytyczna - blokujemy tylko konkretne pole [r][c]
    // pthread_mutex_lock(&args->shared->data_mtx[r][c]);
    // args->shared->data[r][c]++; // [ZMIEN] Operacja na wspolnych danych
    // pthread_mutex_unlock(&args->shared->data_mtx[r][c]);

    int rows = args->shared->rows;
    int cols = args->shared->cols;

    // Zabezpieczenie dla macierzy 1x1, zeby do-while nie krecil sie w nieskonczonosc
    if (rows * cols < 2)
        return NULL;

    int r1 = rand_r(&args->seed) % rows;
    int c1 = rand_r(&args->seed) % cols;
    int idx1 = r1 * cols + c1;

    int r2, c2, idx2;
    do
    {
        r2 = rand_r(&args->seed) % rows;
        c2 = rand_r(&args->seed) % cols;
        idx2 = r2 * cols + c2;
    } while (idx1 == idx2);

    // Jesli drugie pole ma mniejszy indeks liniowy, zamieniamy same wspolrzedne
    // Dzieki temu (r1, c1) ZAWSZE wskazuje na pole o mniejszym indeksie
    if (idx2 < idx1)
    {
        int tmp_r = r1;
        r1 = r2;
        r2 = tmp_r;

        int tmp_c = c1;
        c1 = c2;
        c2 = tmp_c;
    }

    // Blokujemy zawsze w tej samej kolejnosci: najpierw mniejszy indeks, potem wiekszy
    pthread_mutex_lock(&args->shared->data_mtx[r1][c1]);
    pthread_mutex_lock(&args->shared->data_mtx[r2][c2]);

    // [ZMIEN] Operacja na obu polach (np. swap)
    int tmp = args->shared->data[r1][c1];
    args->shared->data[r1][c1] = args->shared->data[r2][c2];
    args->shared->data[r2][c2] = tmp;

    // Odblokowujemy w odwrotnej kolejnosci
    pthread_mutex_unlock(&args->shared->data_mtx[r2][c2]);
    pthread_mutex_unlock(&args->shared->data_mtx[r1][c1]);

    return NULL;
}

// Gdy w treści pada warunek „jeśli pole jest zajęte, wątek rezygnuje z ruchu / wybiera inne”
/*
int r = rand_r(&args->seed) % args->shared->rows;
int c = rand_r(&args->seed) % args->shared->cols;

int res = pthread_mutex_trylock(&args->shared->data_mtx[r][c]);
if (res == 0)
{
    // UDALO SIE zajac pole - jestesmy w sekcji krytycznej
    args->shared->data[r][c]++;

    pthread_mutex_unlock(&args->shared->data_mtx[r][c]);
}
else if (res == EBUSY)
{
    // POLE ZAJETE przez inny watek - nie czekamy, robimy cos innego (np. continue w petli)
}
else
{
    // Prawdziwy blad systemowy (inny niz EBUSY)
    HANDLE_ERR(res);
}
*/

// Czasem macierz danych jest 2D (int**), ale blokuje się całe wiersze naraz
/*
pthread_mutex_t *create_row_mutexes(int rows)
{
    pthread_mutex_t *mtx = malloc(sizeof(pthread_mutex_t) * rows);
    if (mtx == NULL)
        ERR("malloc");

    for (int i = 0; i < rows; i++)
        HANDLE_ERR(pthread_mutex_init(&mtx[i], NULL));

    return mtx;
}

void destroy_row_mutexes(pthread_mutex_t *mtx, int rows)
{
    for (int i = 0; i < rows; i++)
        HANDLE_ERR(pthread_mutex_destroy(&mtx[i]));

    free(mtx);
}

// Uzycie w watku
int r = rand_r(&args->seed) % args->shared->rows;

// Blokujesz caly wiersz 'r' jednym mutexem
pthread_mutex_lock(&args->shared->row_mtx[r]);

// Mozesz bezpiecznie modyfikowac dowolne (lub wszystkie) kolumny w tym wierszu
for (int c = 0; c < args->shared->cols; c++)
{
    args->shared->data[r][c]++;
}

pthread_mutex_unlock(&args->shared->row_mtx[r]);
*/