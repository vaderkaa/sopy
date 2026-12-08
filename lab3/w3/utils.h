#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define EXPIRATION_COUNT 20
#define INTERVAL_NS 30000000L

double now(clockid_t clock_id)
{
    struct timespec time;
    if (clock_gettime(clock_id, &time) == -1)
    {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (double)time.tv_sec + (double)time.tv_nsec / 1000000000.0;
}

double elapsed(clockid_t clock_id, double start) { return now(clock_id) - start; }

void msleep(unsigned int milisec)
{
    time_t sec = (int)(milisec / 1000);
    milisec = milisec - (sec * 1000);
    struct timespec req = {0};
    req.tv_sec = sec;
    req.tv_nsec = milisec * 1000000L;
    while (nanosleep(&req, &req))
        if (errno != EINTR)
        {
            perror("nanosleep");
            exit(EXIT_FAILURE);
        }
}
