#include "video-player.h"
#include <pthread.h>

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

void circular_buffer_push(circular_buffer *buffer, video_frame *frame)
{
    while (1) // czekaj az bufor nie bedzie pelny
    {
        pthread_mutex_lock(&buffer->mtx);
        if (buffer->count < BUFFER_SIZE) // jest wolne miejsce
        {
            buffer->frames[buffer->head] = frame;
            buffer->head = (buffer->head + 1) % BUFFER_SIZE; // zawijanie indeksu
            buffer->count++;
            pthread_mutex_unlock(&buffer->mtx);
            break;
        }
        pthread_mutex_unlock(&buffer->mtx);
        msleep(5);
    }
}

video_frame *circular_buffer_pop(circular_buffer *buffer)
{
    video_frame *frame = NULL;

    while (1) // czekaj az bufor nie bedzie pusty
    {
        pthread_mutex_lock(&buffer->mtx);
        if (buffer->count > 0) // jest jakas klatka do pobrania
        {
            frame = buffer->frames[buffer->tail];
            buffer->frames[buffer->tail] = NULL;
            buffer->tail = (buffer->tail + 1) % BUFFER_SIZE; // zawijanie indeksu
            buffer->count--;
            pthread_mutex_unlock(&buffer->mtx);
            break;
        }
        pthread_mutex_unlock(&buffer->mtx);
        msleep(5);
    }

    return frame;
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

typedef struct shared_state
{
    circular_buffer *dec_to_trans;  // bufor miedzy watkiem 1 a 2
    circular_buffer *trans_to_disp; // bufor miedzy watkiem 2 a 3
} shared_state_t;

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

    shared_state_t shared = {
        .dec_to_trans = circular_buffer_create(),
        .trans_to_disp = circular_buffer_create(),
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

    for (int i = 0; i < 3; i++)
        HANDLE_ERR(pthread_join(targs[i].tid, NULL));

    circular_buffer_destroy(shared.dec_to_trans);
    circular_buffer_destroy(shared.trans_to_disp);
    free(targs);

    exit(EXIT_SUCCESS);
}

void *thread_decode(void *void_ptr)
{
    targs_t *args = void_ptr;

    while (1) // rob kolejne klatki w nieskonczonosc
    {
        video_frame *f = decode_frame();                     // wyprodukuj klatke
        circular_buffer_push(args->shared->dec_to_trans, f); // daj ja do bufora z klatkami oczekujacymi na transformacje
    }

    return NULL;
}

void *thread_transform(void *void_ptr)
{
    targs_t *args = void_ptr;

    while (1) // przerabiaj kolejne klatki w nieskonczonosc
    {
        // wyjmij klatke z bufora z klatkami oczekujacymi na transformacje
        video_frame *f = circular_buffer_pop(args->shared->dec_to_trans);
        transform_frame(f);                                   // przeksztalcamy
        circular_buffer_push(args->shared->trans_to_disp, f); // wloz klatke do bufora z klatkami oczekujacymi na display
    }

    return NULL;
}

void *thread_display(void *void_ptr)
{
    targs_t *args = void_ptr;

    timespec_t last_time = {0, 0};
    timespec_t now;
    const long target_nsec = 33333333L; // 33.33 ms w nanosekundach (30 FPS)

    while (1)
    {
        // wyjmij klatke z bufora klatek oczekujacych na wyswietlenie
        video_frame *f = circular_buffer_pop(args->shared->trans_to_disp);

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