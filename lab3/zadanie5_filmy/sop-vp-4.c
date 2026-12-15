#include "video-player.h"
#include <pthread.h>
#include <signal.h>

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

void msleep(UINT milisec);

// TODO in stage 3
typedef struct circular_buffer
{
    video_frame *frames[BUFFER_SIZE]; // tablica wskaznikow na klatki
    int head;                         // indeks miejsca, gdzie wstawimy nastepny element
    int tail;                         // indeks miejsca, skad pobierzemy element
    int count;                        // aktualna liczba elementow w buforze
    pthread_mutex_t mtx;              // jeden mutex do synchronizacji tablicy
} circular_buffer;

typedef struct shared_state
{
    circular_buffer *dec_to_trans;  // bufor miedzy watkiem 1 a 2
    circular_buffer *trans_to_disp; // bufor miedzy watkiem 2 a 3

    int quit_flag;            // flaga konca pracy (1 = przyszedl SIGINT)
    pthread_mutex_t quit_mtx; // mutex do flagi quit_flag
} shared_state_t;

int should_stop(shared_state_t *shared)
{
    pthread_mutex_lock(&shared->quit_mtx);
    int stop = shared->quit_flag;
    pthread_mutex_unlock(&shared->quit_mtx);
    return stop;
}

circular_buffer *circular_buffer_create()
{
    circular_buffer *buffer = malloc(sizeof(circular_buffer)); // alokacja struktury
    if (buffer == NULL)
        ERR("malloc");

    for (int i = 0; i < BUFFER_SIZE; i++)
        buffer->frames[i] = NULL;

    buffer->head = 0;
    buffer->tail = 0;
    buffer->count = 0;
    HANDLE_ERR(pthread_mutex_init(&buffer->mtx, NULL));

    return buffer;
}

int circular_buffer_push(circular_buffer *buffer, video_frame *frame, shared_state_t *shared)
{
    while (!should_stop(shared)) // czekaj az bufor nie bedzie pelny
    {
        pthread_mutex_lock(&buffer->mtx);
        if (buffer->count < BUFFER_SIZE) // jest wolne miejsce
        {
            buffer->frames[buffer->head] = frame;
            buffer->head = (buffer->head + 1) % BUFFER_SIZE; // zawijanie indeksu
            buffer->count++;
            pthread_mutex_unlock(&buffer->mtx);
            return 0;
        }
        pthread_mutex_unlock(&buffer->mtx);
        msleep(5);
    }
    return -1; // przerwano przez SIGINT
}

video_frame *circular_buffer_pop(circular_buffer *buffer, shared_state_t *shared)
{
    video_frame *frame = NULL;

    while (!should_stop(shared)) // czekaj az bufor nie bedzie pusty
    {
        pthread_mutex_lock(&buffer->mtx);
        if (buffer->count > 0) // jest jakas klatka do pobrania
        {
            frame = buffer->frames[buffer->tail];
            buffer->frames[buffer->tail] = NULL;
            buffer->tail = (buffer->tail + 1) % BUFFER_SIZE; // zawijanie indeksu
            buffer->count--;
            pthread_mutex_unlock(&buffer->mtx);
            return frame;
        }
        pthread_mutex_unlock(&buffer->mtx);
        msleep(5);
    }

    return NULL; // przerwano przez SIGINT
}

void circular_buffer_destroy(circular_buffer *buffer)
{
    for (int i = 0; i < BUFFER_SIZE; i++)
    {
        if (buffer->frames[i] != NULL)
            free(buffer->frames[i]);
        // normalnie display zwalnia klatki, ale jesli przerwiemy program SIGINT to trzeba zwolnic
    }
    HANDLE_ERR(pthread_mutex_destroy(&buffer->mtx));
    free(buffer);
}

typedef struct targs
{
    pthread_t tid;
    unsigned int seed;
    int id;
    shared_state_t *shared;
} targs_t;

void *thread_decode(void *void_ptr);
void *thread_transform(void *void_ptr);
void *thread_display(void *void_ptr);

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

int main(int argc, char *argv[])
{
    UNUSED(argc);
    UNUSED(argv);

    sigset_t old_mask, new_mask;
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGINT);
    HANDLE_ERR(pthread_sigmask(SIG_BLOCK, &new_mask, &old_mask)); // blokujemy SIGINT przed stworzeniem watkow

    shared_state_t shared = {
        .dec_to_trans = circular_buffer_create(),
        .trans_to_disp = circular_buffer_create(),
        .quit_flag = 0,
        .quit_mtx = PTHREAD_MUTEX_INITIALIZER,
    };

    targs_t *targs = malloc(sizeof(targs_t) * 3);
    if (targs == NULL)
        ERR("malloc");

    srand(time(NULL));
    for (int i = 0; i < 3; i++)
    {
        targs[i].seed = rand();
        targs[i].id = i;
        targs[i].shared = &shared;
    }

    HANDLE_ERR(pthread_create(&targs[0].tid, NULL, thread_decode, &targs[0]));
    HANDLE_ERR(pthread_create(&targs[1].tid, NULL, thread_transform, &targs[1]));
    HANDLE_ERR(pthread_create(&targs[2].tid, NULL, thread_display, &targs[2]));

    int signo;
    HANDLE_ERR(sigwait(&new_mask, &signo)); // watek glowny czeka na SIGINT (ctrl+c)

    pthread_mutex_lock(&shared.quit_mtx);
    shared.quit_flag = 1; // sygnalizujemy watkom koniec pracy
    pthread_mutex_unlock(&shared.quit_mtx);

    for (int i = 0; i < 3; i++)
        HANDLE_ERR(pthread_join(targs[i].tid, NULL));

    circular_buffer_destroy(shared.dec_to_trans);
    circular_buffer_destroy(shared.trans_to_disp);
    HANDLE_ERR(pthread_mutex_destroy(&shared.quit_mtx));
    free(targs);

    HANDLE_ERR(pthread_sigmask(SIG_SETMASK, &old_mask, NULL));

    exit(EXIT_SUCCESS);
}

void *thread_decode(void *void_ptr)
{
    targs_t *args = void_ptr;

    while (!should_stop(args->shared)) // rob kolejne klatki w nieskonczonosc
    {
        video_frame *f = decode_frame();                                            // wyprodukuj klatke
        if (circular_buffer_push(args->shared->dec_to_trans, f, args->shared) != 0) // daj ja do bufora z klatkami oczekujacymi na transformacje
        {
            free(f); // nie udalo sie wrzucic bo przyszedl SIGINT, zwalniamy
            break;
        }
    }

    return NULL;
}

void *thread_transform(void *void_ptr)
{
    targs_t *args = void_ptr;

    while (!should_stop(args->shared)) // przerabiaj kolejne klatki w nieskonczonosc
    {
        // wyjmij klatke z bufora z klatkami oczekujacymi na transformacje
        video_frame *f = circular_buffer_pop(args->shared->dec_to_trans, args->shared);
        if (f == NULL)
            break;

        transform_frame(f);                                                          // przeksztalcamy
        if (circular_buffer_push(args->shared->trans_to_disp, f, args->shared) != 0) // wloz klatke do bufora z klatkami oczekujacymi na display
        {
            free(f); // nie udalo sie wrzucic bo przyszedl SIGINT, zwalniamy
            break;
        }
    }

    return NULL;
}

void *thread_display(void *void_ptr)
{
    targs_t *args = void_ptr;

    timespec_t last_time = {0, 0};
    timespec_t now;
    const long target_nsec = 33333333L; // 33.33 ms w nanosekundach (30 FPS)

    while (!should_stop(args->shared))
    {
        // wyjmij klatke z bufora klatek oczekujacych na wyswietlenie
        video_frame *f = circular_buffer_pop(args->shared->trans_to_disp, args->shared);
        if (f == NULL)
            break;

        if (clock_gettime(CLOCK_REALTIME, &now))
            ERR("clock_gettime");

        long elapsed = ELAPSED(last_time, now); // ile nanosekund minelo od ostatniej klatki
        if (elapsed < target_nsec)
        {
            timespec_t req = {.tv_sec = 0, .tv_nsec = target_nsec - elapsed};
            TEMP_FAILURE_RETRY(nanosleep(&req, &req)); // dosypiamy reszte czasu za pomoca nanosleep i makra
        }

        if (clock_gettime(CLOCK_REALTIME, &last_time))
            ERR("clock_gettime");

        display_frame(f); // wyswietlamy klatke
    }

    return NULL;
}