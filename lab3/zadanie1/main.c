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
} targs_t;

void *thread_work(void *void_ptr);

void create_threads(int thread_count, targs_t **targs_ptr)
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

        HANDLE_ERR(pthread_create(&(targs[i].tid), NULL, thread_work, &targs[i]));
    }
}

void usage(char *pname)
{
    fprintf(stderr, "Usage: %s [num_threads > 0]\n", pname);
    exit(EXIT_FAILURE);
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

    for (int i = 0; i < thread_count; i++)
        HANDLE_ERR(pthread_join(targs[i].tid, NULL));

    free(targs);

    exit(EXIT_SUCCESS);
}

void *thread_work(void *void_ptr)
{
    targs_t *args = void_ptr;

    printf("[Thread %d] *\n", args->id);

    return NULL;
}