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

// TODO in stage 3
typedef struct circular_buffer
{
} circular_buffer;

// circular_buffer* circular_buffer_create() {}
// void circular_buffer_push(circular_buffer* buffer, video_frame* frame) {}
// video_frame* circular_buffer_pop(circular_buffer* buffer) {}
// void circular_buffer_destroy(circular_buffer* buffer) {}

typedef struct shared_state
{
    video_frame *dec_to_trans;     // miejsce na 1 adres miedzy watkiem 1 a 2
    pthread_mutex_t dec_trans_mtx; // klodka do tego miejsca

    video_frame *trans_to_disp;     // miejsce na 1 adres miedzy watkiem 2 a 3
    pthread_mutex_t trans_disp_mtx; // klodka do tego miejsca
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
void msleep(UINT milisec);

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
        .dec_to_trans = NULL,
        .dec_trans_mtx = PTHREAD_MUTEX_INITIALIZER,
        .trans_to_disp = NULL,
        .trans_disp_mtx = PTHREAD_MUTEX_INITIALIZER,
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

    HANDLE_ERR(pthread_mutex_destroy(&shared.dec_trans_mtx));
    HANDLE_ERR(pthread_mutex_destroy(&shared.trans_disp_mtx));
    free(targs);

    exit(EXIT_SUCCESS);
}

void *thread_decode(void *void_ptr)
{
    targs_t *args = void_ptr;

    while (1) // rob kolejne klatki w nieskonczonosc
    {
        video_frame *f = decode_frame(); // wyprodukuj klatke

        while (1) // czekaj az bedzie mozna oddac klatke
        {
            pthread_mutex_lock(&args->shared->dec_trans_mtx);
            if (args->shared->dec_to_trans == NULL) // watek 2 juz odebral poprzednia klatke, wkladamy ja
            {
                args->shared->dec_to_trans = f;
                pthread_mutex_unlock(&args->shared->dec_trans_mtx);
                break;
            }
            pthread_mutex_unlock(&args->shared->dec_trans_mtx);
            msleep(5);
        }
    }

    return NULL;
}

void *thread_transform(void *void_ptr)
{
    targs_t *args = void_ptr;

    while (1) // przerabiaj kolejne klatki w nieskonczonosc
    {
        video_frame *f = NULL;

        while (1) // czekaj az pojawi sie klatka do przetworzenia
        {
            pthread_mutex_lock(&args->shared->dec_trans_mtx);
            if (args->shared->dec_to_trans != NULL) // pojawila sie klatka
            {
                f = args->shared->dec_to_trans;    // przekazujemy do zmiennej lokalnej
                args->shared->dec_to_trans = NULL; // zwalniamy miejsce na kolejna klatke
                pthread_mutex_unlock(&args->shared->dec_trans_mtx);
                break;
            }
            pthread_mutex_unlock(&args->shared->dec_trans_mtx);
            msleep(5);
        }

        transform_frame(f); // przeksztalcamy

        while (1) // czekaj az bedzie mozna ja przekazac do display
        {
            pthread_mutex_lock(&args->shared->trans_disp_mtx);
            if (args->shared->trans_to_disp == NULL) // display jest wolne
            {
                args->shared->trans_to_disp = f;
                pthread_mutex_unlock(&args->shared->trans_disp_mtx);
                break;
            }
            pthread_mutex_unlock(&args->shared->trans_disp_mtx);
            msleep(5);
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

    while (1)
    {
        video_frame *f = NULL; // miejsce na klatke do odebrania

        while (1) // czekaj az pojawi sie klatka do wyswietlenia
        {
            pthread_mutex_lock(&args->shared->trans_disp_mtx);
            if (args->shared->trans_to_disp != NULL) // pojawila sie klatka do wyswietlenia
            {
                f = args->shared->trans_to_disp;
                args->shared->trans_to_disp = NULL;
                pthread_mutex_unlock(&args->shared->trans_disp_mtx);
                break;
            }
            pthread_mutex_unlock(&args->shared->trans_disp_mtx);
            msleep(5);
        }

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