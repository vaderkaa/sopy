#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>

#define ERR(source) (perror(source), fprintf(stderr, "%s:%d\n", __FILE__, __LINE__), exit(EXIT_FAILURE))

#define FILE_BUF_LEN 256
#define CANDIDATES 256

/**
 * @struct queue
 * @brief Data structure to represent a thread-safe queue.
 */
struct queue
{
    pthread_mutex_t mutex; /**< Mutex for thread synchronization. */
    char** paths;          /**< Array to store paths in the queue. */
    int head;              /**< Index of the head of the queue. */
    int tail;              /**< Index of the tail of the queue. */
    int count;             /**< Current number of elements in the queue. */
    int size;              /**< Maximum size of the queue. */
    int completed_adding;  /**< Flag to indicate all paths have been added to the queue. */
};

struct thread_args
{
    pthread_t thread_id;
    int* votes;
    pthread_mutex_t* mutexes;
    struct queue* queue;
    sigset_t mask;
    int* do_work;
};

void ms_sleep(int ms)
{
    struct timespec time = {0L, ms * 1000000L};
    nanosleep(&time, NULL);
}

/**
 * @brief Initializes a queue.
 *
 * Allocates memory for a new queue instance and initializes its members.
 *
 * @param size The maximum number of paths the queue can hold.
 * @return Pointer to the initialized queue.
 */
struct queue* queue_init(int size)
{
    struct queue* queue = malloc(sizeof(struct queue));
    if (!queue)
        ERR("malloc");

    queue->paths = (char**)malloc(sizeof(char*) * size);
    if (!queue->paths)
    {
        ERR("malloc");
    }

    queue->head = 0;
    queue->tail = 0;
    queue->count = 0;
    queue->size = size;
    queue->completed_adding = 0;

    pthread_mutex_init(&queue->mutex, NULL);

    return queue;
}

/**
 * @brief Adds a path to the queue.
 *
 * Waits 50ms if the queue is full until space becomes available (busy-wait loop).
 * Returns 0 if queue_complete_adding was called, 1 if the item was successfully added.
 *
 * @note This function duplicates the input string using `strdup`. The caller
 *       is responsible for freeing the memory of the input string if necessary,
 *       but the queue manages its own storage for paths.
 *
 * @param queue Pointer to the queue.
 * @param path Task to add to the queue (a string).
 * @return Flag if the operation was successful.
 */
int queue_enqueue(struct queue* queue, char* path)
{
    while (1)
    {
        pthread_mutex_lock(&queue->mutex);

        if (queue->completed_adding)
        {
            pthread_mutex_unlock(&queue->mutex);
            return 0;
        }

        if (queue->count < queue->size)
        {
            queue->paths[queue->tail] = strdup(path);
            queue->tail = (queue->tail + 1) % queue->size;
            queue->count++;
            pthread_mutex_unlock(&queue->mutex);
            break;
        }

        pthread_mutex_unlock(&queue->mutex);
        ms_sleep(50);
    }

    return 1;
}

/**
 * @brief Marks the queue as no longer accepting new paths.
 *
 * This indicates that no more paths will be added to the queue.
 *
 * @param queue Pointer to the queue.
 */
void queue_complete_adding(struct queue* queue) { queue->completed_adding = 1; }

/**
 * @brief Removes a path from the queue.
 *
 * Waits 5ms if the queue is empty until a new path is available. (busy-wait loop).
 * Returns NULL if no paths are available and queue_complete_adding was called.
 *
 * @param queue Pointer to the queue.
 * @return Pointer to the path string. NULL if no paths are available and adding is completed.
 */
char* queue_dequeue(struct queue* queue)
{
    while (1)
    {
        pthread_mutex_lock(&queue->mutex);

        if (queue->count == 0 && queue->completed_adding)
        {
            pthread_mutex_unlock(&queue->mutex);
            return NULL;
        }

        if (queue->count != 0)
        {
            char* path = queue->paths[queue->head];
            queue->paths[queue->head] = NULL;
            queue->head = (queue->head + 1) % queue->size;
            queue->count--;
            pthread_mutex_unlock(&queue->mutex);
            return path;
        }

        pthread_mutex_unlock(&queue->mutex);
        ms_sleep(5);
    }
}

/**
 * @brief Cleans up the queue and releases all resources.
 *
 * Frees memory allocated for the paths and the queue structure.
 * Destroys the mutex associated with the queue.
 *
 * @param queue Pointer to the queue to be disposed.
 */
void queue_dispose(struct queue* queue)
{
    pthread_mutex_lock(&queue->mutex);
    for (int i = 0; i < queue->size; i++)
    {
        free(queue->paths[i]);
    }
    free(queue->paths);
    pthread_mutex_unlock(&queue->mutex);
    pthread_mutex_destroy(&queue->mutex);
    free(queue);
}

ssize_t bulk_read(int fd, char* buf, size_t count)
{
    ssize_t c;
    ssize_t len = 0;
    do
    {
        c = TEMP_FAILURE_RETRY(read(fd, buf, count));
        if (c < 0)
            return c;
        if (c == 0)
            return len;  // EOF
        buf += c;
        len += c;
        count -= c;
    } while (count > 0);
    return len;
}

void usage(int argc, char* argv[])
{
    printf("%s p t\n", argv[0]);
    printf("\tp - path to file to be encrypted\n");
    printf("\t1 <= q <= 8 - size of paths queue\n");
    printf("\t1 <= t <= 16 - number of processing threads\n");
    exit(EXIT_FAILURE);
}

void scan_dir(const char* path, struct queue* queue)
{
    struct dirent* entry;
    DIR* dir = opendir(path);
    struct stat fstat;

    if (dir == NULL)
    {
        ERR("opendir");
    }

    while ((entry = readdir(dir)) != NULL)
    {
        char full_path[PATH_MAX];
        snprintf(full_path, sizeof(full_path), "%s/%s", path, entry->d_name);

        if (lstat(full_path, &fstat) == -1)
        {
            ERR("lstat");
        }

        if (S_ISREG(fstat.st_mode))
        {
            printf("Enqueuing file: %s\n", full_path);
            if (!queue_enqueue(queue, full_path))
                break;
        }
    }

    if (closedir(dir))
        ERR("closedir");
}

void* reading_func(void* args)
{
    struct thread_args* thread_args = args;
    char* path;
    while (*(thread_args->do_work) && (path = queue_dequeue(thread_args->queue)) != NULL)
    {
        printf("Thread(%ld) reading file: %s\n", thread_args->thread_id, path);

        int fd = open(path, O_RDONLY);
        char file_buf[FILE_BUF_LEN];

        while (thread_args->do_work)
        {
            const ssize_t read_size = bulk_read(fd, file_buf, FILE_BUF_LEN);
            if (read_size == -1)
                ERR("bulk_read");

            if (read_size == 0)
                break;

            for (int i = 0; i < read_size; ++i)
            {
                if (!(*thread_args->do_work))
                    break;
                int idx = (unsigned char)file_buf[i];
                pthread_mutex_lock(&thread_args->mutexes[idx]);
                thread_args->votes[idx]++;
                pthread_mutex_unlock(&thread_args->mutexes[idx]);
                ms_sleep(1);
            }
        }

        free(path);
        close(fd);
    }

    printf("Thread(%ld) exiting\n", thread_args->thread_id);
    return NULL;
}

void print_votes(int votes[CANDIDATES])
{
    for (int i = 0; i < CANDIDATES; i++)
        printf("%3d ", votes[i]);
    printf("\n");
}

void* signal_handling_func(void* args)
{
    struct thread_args* thread_args = args;
    int sig_no;
    while (1)
    {
        if (sigwait(&thread_args->mask, &sig_no))
            ERR("sigwait failed.");
        switch (sig_no)
        {
            case SIGUSR1:
                for (int i = 0; i < CANDIDATES; i++)
                    pthread_mutex_lock(&thread_args->mutexes[i]);

                print_votes(thread_args->votes);

                for (int i = 0; i < CANDIDATES; i++)
                    pthread_mutex_unlock(&thread_args->mutexes[i]);

                break;
            case SIGINT:
                *thread_args->do_work = 0;
                queue_complete_adding(thread_args->queue);
                printf("Signal thread(%ld) exiting\n", thread_args->thread_id);
                return NULL;
            default:
                printf("unexpected signal %d\n", sig_no);
                exit(EXIT_FAILURE);
        }
    }
}

struct thread_args* thread_args_init(int num_threads, int queue_size, sigset_t mask)
{
    struct thread_args* args = malloc(num_threads * sizeof(struct thread_args));

    args->mask = mask;

    int* votes = calloc(CANDIDATES, sizeof(int));

    int* do_work = malloc(sizeof(int));
    *do_work = 1;

    pthread_mutex_t* mutexes = malloc(CANDIDATES * sizeof(pthread_mutex_t));
    for (int i = 0; i < CANDIDATES; ++i)
    {
        pthread_mutex_init(&mutexes[i], NULL);
    }

    struct queue* queue = queue_init(queue_size);

    for (int i = 0; i < num_threads; ++i)
    {
        args[i].mutexes = mutexes;
        args[i].queue = queue;
        args[i].votes = votes;
        args[i].do_work = do_work;
    }

    return args;
}

void thread_args_destroy(struct thread_args* args)
{
    for (int i = 0; i < CANDIDATES; ++i)
    {
        pthread_mutex_destroy(&args->mutexes[i]);
    }
    free(args->mutexes);
    free(args->votes);
    free(args->do_work);
    queue_dispose(args->queue);
    free(args);
}

void create_threads(struct thread_args* args, int num_threads)
{
    if (pthread_create(&(args->thread_id), NULL, signal_handling_func, args))
        ERR("pthread_create");
    for (int i = 1; i < num_threads; ++i)
    {
        if (pthread_create(&(args[i].thread_id), NULL, reading_func, &args[i]))
            ERR("pthread_create");
    }
}

void join_threads(struct thread_args* args, int num_threads)
{
    for (int i = 1; i < num_threads; ++i)
    {
        if (pthread_join(args[i].thread_id, NULL))
            ERR("pthread_join");
    }

    if (kill(getpid(), SIGINT))
        ERR("kill");

    if (pthread_join(args->thread_id, NULL))
        ERR("pthread_join");
}

int main(int argc, char* argv[])
{
    if (argc < 4)
        usage(argc, argv);

    char* path = argv[1];
    int queue_size = atoi(argv[2]);
    int num_threads = atoi(argv[3]);

    if (queue_size < 1 || queue_size > 8 || num_threads < 1 || num_threads > 16)
        usage(argc, argv);

    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGUSR1);
    if (pthread_sigmask(SIG_BLOCK, &mask, NULL))
        ERR("pthread_sigmask");

    struct thread_args* args = thread_args_init(num_threads + 1, queue_size, mask);
    create_threads(args, num_threads + 1);

    scan_dir(path, args->queue);
    queue_complete_adding(args->queue);

    join_threads(args, num_threads + 1);
    print_votes(args->votes);

    thread_args_destroy(args);
    exit(EXIT_SUCCESS);
}
