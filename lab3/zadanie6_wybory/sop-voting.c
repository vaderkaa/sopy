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
#include <unistd.h>

#define ERR(source) (perror(source), fprintf(stderr, "%s:%d\n", __FILE__, __LINE__), exit(EXIT_FAILURE))

#define CANDIDATES 256

/**
- @struct queue
- @brief Data structure to represent a thread-safe queue.
 */
struct queue
{
    char **paths;         /**< Array to store paths in the queue. */
    int head;             /**< Index of the head of the queue. */
    int tail;             /**< Index of the tail of the queue. */
    int count;            /**< Current number of elements in the queue. */
    int size;             /**< Maximum size of the queue. */
    int completed_adding; /**< Flag to indicate all paths have been added to the queue. */
    pthread_mutex_t mutex;
};

/**
- @brief Initializes a queue.
 *
- Allocates memory for a new queue instance and initializes its members.
 *
- @param size The maximum number of paths the queue can hold.
- @return Pointer to the initialized queue.
 */
struct queue *queue_init(int size)
{
    struct queue *queue = malloc(sizeof(struct queue));
    if (queue == NULL)
        ERR("malloc");

    queue->paths = calloc(size, sizeof(char *)); // rezerwuje size wskaznikow na char i zapisuje pod adresem queue->paths
    if (queue->paths == NULL)
        ERR("calloc");

    queue->head = 0;
    queue->tail = 0;
    queue->count = 0;
    queue->size = size;
    queue->completed_adding = 0;

    if (pthread_mutex_init(&queue->mutex, NULL) != 0)
        ERR("pthread_mutex_init");

    return queue;
}

/**
- @brief Adds a path to the queue.
 *
- Waits 50ms if the queue is full until space becomes available (busy-wait loop).
- Returns 0 if queue_complete_adding was called, 1 if the item was successfully added.
 *
- @note This function duplicates the input string using `strdup`. The caller
-       is responsible for freeing the memory of the input string if necessary,
-       but the queue manages its own storage for paths.
 *
- @param queue Pointer to the queue.
- @param path Task to add to the queue (a string).
- @return Flag if the operation was successful.
 */
int queue_enqueue(struct queue *queue, char *path)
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
            char *copy = strdup(path);
            if (copy == NULL)
                ERR("strdup");

            queue->paths[queue->tail] = copy;
            queue->tail = (queue->tail + 1) % queue->size;
            queue->count++;
            pthread_mutex_unlock(&queue->mutex);
            return 1;
        }
        pthread_mutex_unlock(&queue->mutex);
        usleep(50000);
    }
}

/**
- @brief Marks the queue as no longer accepting new paths.
 *
- This indicates that no more paths will be added to the queue.
 *
- @param queue Pointer to the queue.
 */
void queue_complete_adding(struct queue *queue)
{
    pthread_mutex_lock(&queue->mutex);
    queue->completed_adding = 1;
    pthread_mutex_unlock(&queue->mutex);
}

/**
- @brief Removes a path from the queue.
 *
- Waits 5ms if the queue is empty until a new path is available. (busy-wait loop).
- Returns NULL if no paths are available and queue_complete_adding was called.
 *
- @param queue Pointer to the queue.
- @return Pointer to the path string. NULL if no paths are available and adding is completed.
 */
char *queue_dequeue(struct queue *queue)
{
    while (1)
    {
        pthread_mutex_lock(&queue->mutex);
        if (queue->count > 0)
        {
            char *path = queue->paths[queue->head];
            queue->paths[queue->head] = NULL;
            queue->head = (queue->head + 1) % queue->size;
            queue->count--;
            pthread_mutex_unlock(&queue->mutex);
            return path;
        }
        if (queue->completed_adding)
        {
            pthread_mutex_unlock(&queue->mutex);
            return NULL;
        }
        pthread_mutex_unlock(&queue->mutex);
        usleep(5000);
    }
}

/**
- @brief Cleans up the queue and releases all resources.
 *
- Frees memory allocated for the paths and the queue structure.
- Destroys the mutex associated with the queue.
 *
- @param queue Pointer to the queue to be disposed.
 */
void queue_dispose(struct queue *queue)
{
    for (int i = 0; i < queue->count; i++)
    {
        int idx = (queue->head + i) % queue->size;
        free(queue->paths[idx]);
    }
    free(queue->paths);
    pthread_mutex_destroy(&queue->mutex);
    free(queue);
}

ssize_t bulk_read(int fd, char *buf, size_t count)
{
    ssize_t c;
    ssize_t len = 0;
    do
    {
        c = TEMP_FAILURE_RETRY(read(fd, buf, count));
        if (c < 0)
            return c;
        if (c == 0)
            return len; // EOF
        buf += c;
        len += c;
        count -= c;
    } while (count > 0);
    return len;
}

void usage(int argc, char *argv[])
{
    printf("%s p t\n", argv[0]);
    printf("\tp - path to file to be encrypted\n");
    printf("\t1 <= q <= 8 - size of paths queue\n");
    printf("\t1 <= t <= 16 - number of processing threads\n");
    exit(EXIT_FAILURE);
}

void print_votes(int votes[CANDIDATES])
{
    for (int i = 0; i < CANDIDATES; i++)
        printf("%3d ", votes[i]);
    printf("\n");
}

int main(int argc, char *argv[])
{
    struct queue *q1 = queue_init(4);
    queue_enqueue(q1, "data/alabama");
    queue_enqueue(q1, "data/arkansas");
    char *path = queue_dequeue(q1);
    puts(path ? path : "Path shouldn't be NULL");
    free(path);
    queue_dispose(q1);

    struct queue *q2 = queue_init(2);
    queue_enqueue(q2, "data/alabama");
    queue_enqueue(q2, "data/arkansas");
    queue_complete_adding(q2);
    puts("Enqueue shouldn't block after complete adding");
    queue_enqueue(q2, "data/california");
    free(queue_dequeue(q2));
    free(queue_dequeue(q2));
    puts("Dequeue shouldn't block after complete adding");
    queue_dequeue(q2);
    queue_dispose(q2);

    exit(EXIT_SUCCESS);
}