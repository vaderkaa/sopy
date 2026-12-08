#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAXLINE 4096
#define DEFAULT_ARRAYSIZE 10
#define DELETED_ITEM -1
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

typedef struct argsSignalHandler
{
    pthread_t tid;                // identyfikator watku sygnalowego, zeby main mogl potem na niego zaczekac w join
    int *pArrayCount;             // wskaznik na aktualna liczbe elementow w tablicy
    int *array;                   // wskaznik na tablice liczb
    pthread_mutex_t *pmxArray;    // mutex chroniacy array i pArrayCount
    sigset_t *pMask;              // wskaznik na zestaw zablokowanych sygnalow
    bool *pQuitFlag;              // wskaznik na wspolna flage zakonczenia programu
    pthread_mutex_t *pmxQuitFlag; // mutex chroniacy flage
} argsSignalHandler_t;

void ReadArguments(int argc, char **argv, int *arraySize); // parsuje argumenty wywolania programu
// i zapisuje rozmiar tablicy pod podany adres
void removeItem(int *array, int *arrayCount, int index); // usuwa element na podanym index w tablicy i zmienia counta
void printArray(int *array, int arraySize);              // wypisuje aktualna zawartosc tablicy na ekran
void *signal_handling(void *);                           // petla watku od sygnalow, w kolko czeka na sygnal przez sigwait
// a w switch wykonuje operacje

int main(int argc, char **argv)
{
    int arraySize, *array;
    bool quitFlag = false;
    pthread_mutex_t mxQuitFlag = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_t mxArray = PTHREAD_MUTEX_INITIALIZER;
    ReadArguments(argc, argv, &arraySize);
    int arrayCount = arraySize;
    if ((array = (int *)malloc(sizeof(int) * arraySize)) == NULL) // musze to potem zwolnic!!!
        ERR("Malloc error for array!");
    for (int i = 0; i < arraySize; i++)
        array[i] = i + 1; // lista liczb od 1 do k
    sigset_t oldMask, newMask;
    sigemptyset(&newMask);
    sigaddset(&newMask, SIGINT);
    sigaddset(&newMask, SIGQUIT);
    HANDLE_ERR(pthread_sigmask(SIG_BLOCK, &newMask, &oldMask));
    // dodaje do maski biezacego watku blokowanie tych 2 sygnalow (dziedzicza ja kolejne watki)

    // mozna zainicjalizowac w klamrach i wtedy zeruje niepodane pola
    argsSignalHandler_t args;
    args.pArrayCount = &arrayCount;
    args.array = array;
    args.pmxArray = &mxArray; // mutexy zainicjalizowalam jako zwykle zmienne, wiec przekazuje ich adres, zeby miec wskazniki
    args.pMask = &newMask;
    args.pQuitFlag = &quitFlag;
    args.pmxQuitFlag = &mxQuitFlag;
    // tam gdzie trafi id watku, parametry domyslne, wywoluje funkcje signal_handling z parametrami args
    HANDLE_ERR(pthread_create(&args.tid, NULL, signal_handling, &args));

    while (true)
    {
        pthread_mutex_lock(&mxQuitFlag);
        if (quitFlag == true) // konczymy dzialanie programu
        {
            pthread_mutex_unlock(&mxQuitFlag);
            break;
        }
        else
        {
            pthread_mutex_unlock(&mxQuitFlag);
            pthread_mutex_lock(&mxArray); // zaraz bedziemy wypisywac tablice, wiec lockujemy
            printArray(array, arraySize);
            pthread_mutex_unlock(&mxArray);
            sleep(1); // spimy na sekunde
        }
    }
    HANDLE_ERR(pthread_join(args.tid, NULL)); // czekamy az watek od sygnalow sie skonczy
    // zeby nie zwolnic nic kiedy watek jeszcze z tego korzysta
    free(array);                                              // musze zwolnic, bo zmallocowalam
    HANDLE_ERR(pthread_sigmask(SIG_SETMASK, &oldMask, NULL)); // przywraca maske sprzed startu programu
    exit(EXIT_SUCCESS);
}

void ReadArguments(int argc, char **argv, int *arraySize)
{
    *arraySize = DEFAULT_ARRAYSIZE; // domyslna wartosc parametru

    if (argc >= 2)
    {
        *arraySize = atoi(argv[1]); // zignoruje bledy np. 12abc lub dodatkowe wartosci np. ./program 10 20 30
        if (*arraySize <= 0)
        {
            printf("Invalid value for 'array size'");
            exit(EXIT_FAILURE);
        }
    }
}

void removeItem(int *array, int *arrayCount, int index)
{
    int curIndex = -1;
    int i = -1;
    while (curIndex != index)
    {
        i++;
        if (array[i] != DELETED_ITEM) // w przeciwnym wypadku pomijamy
            curIndex++;
    }
    array[i] = DELETED_ITEM;
    *arrayCount -= 1;
}

void printArray(int *array, int arraySize)
{
    printf("[");
    for (int i = 0; i < arraySize; i++)
        if (array[i] != DELETED_ITEM)
            printf(" %d", array[i]);
    printf(" ]\n");
}

void *signal_handling(void *voidArgs)
{
    argsSignalHandler_t *args = voidArgs; // odzysujemy typ
    int signo;
    srand(time(NULL));
    for (;;)
    {
        HANDLE_ERR(sigwait(args->pMask, &signo)); // zestaw sygnalow, na ktore chcemy czekac i parametr wyjsciowy

        switch (signo)
        {
        case SIGINT:                            // usuwa losowa liczbe z listy
            pthread_mutex_lock(args->pmxArray); // chroni tablice
            if (*args->pArrayCount > 0)
                removeItem(args->array, args->pArrayCount, rand() % (*args->pArrayCount));
            // losuje index z przedzialu [o, pArrayCount - 1]
            pthread_mutex_unlock(args->pmxArray);
            break;
        case SIGQUIT: // ustawia flage stop i konczy dzialanie (watku sygnalowego, a potem w sumie maina)
            pthread_mutex_lock(args->pmxQuitFlag);
            *args->pQuitFlag = true;
            pthread_mutex_unlock(args->pmxQuitFlag);
            return NULL;
        default:
            printf("unexpected signal %d\n", signo);
            exit(1);
        }
    }
    return NULL;
}