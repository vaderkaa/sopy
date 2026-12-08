#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define MAXLINE 4096
#define DEFAULT_STUDENT_COUNT 100
#define ELAPSED(start, end) ((end).tv_sec - (start).tv_sec) + (((end).tv_nsec - (start).tv_nsec) * 1.0e-9)
// sumuje pelne sekundy i ulamek sekundy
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

typedef unsigned int UINT;          // tworzy alias dla istniejacego typu danych, zamiast pisac dlugie unsigned int bedziemy pisac UINT
typedef struct timespec timespec_t; // zamiast struct timespec start; bedziemy pisac timespec_t start;

// TEJ STRUKTURY UZYWA TYLKO MAIN, przechowuje dane o wszystkich studentach, tej struktury uzywa tylko main do zarzadzania nimi
typedef struct studentList
{
    bool *removed;         // dynamicznie alokowana tablica booli, dla kazdego studenta (wyrzucony - true, studiuje - false)
    pthread_t *thStudents; // tablica ID watkow, po jednym dla kazdego studenta
    // main potrzebuje jej do wywolania cancel i do joinowania
    int count;   // poczatkowa liczba studentow
    int present; // aktualna liczba studentow

    bool *graduated;        // true oznacza, ze student obronil inzyniera (nie mozna go juz wyrzucic)
    pthread_mutex_t mxList; // chroni removed, graduated, present
} studentsList_t;           // alias

// STRUKTURA WSPOLDZIELONA MIEDZY WSZYSTKIMI WATKAMI, przechowuje stan uczelni i chroni przed jednoczesna modyfikacja
typedef struct yearCounters // kazdy student dostaje jej adres
{
    int values[4];                 // 4 liczniki osob na poszczegolnych etapach studiow
    pthread_mutex_t mxCounters[4]; // 4 osobne mutexy dla kazdego licznika
} yearCounters_t;

typedef struct studentArgs
{
    yearCounters_t *pYearCounters;
    studentsList_t *pStudentsList;
    int id;
} studentArgs_t;

// ARGUMENTY DLA KAZDEGO WATKU STUDENTA, pozwala przekazac argumenty na raz funkcjom
typedef struct argsModify
{
    yearCounters_t *pYearCounters; // wskaznik na wspolna strukture z licznikami i mutexami, zeby funkcja mogla je zmieniac
    int year;                      // aktualny rok studiow tego konkretnego studenta
} argsModify_t;

void ReadArguments(int argc, char **argv, int *studentsCount); // czyta argumenty programu
void *student_life(void *);                                    // glowna funkcja wykonywana przez kazdy watek studenta
void increment_counter(argsModify_t *args);                    // zwieksza o 1 licznik osob na roku danego studenta
void decrement_counter(void *_args);                           // zmniejsza o 1
void msleep(UINT milisec);                                     // usypia watek na podana liczbe MILIsekund
void kick_student(studentsList_t *studentsList);               // losuje jednego ze studentow, wysyla mu pthread_cancel i oznacza jako wyjebanego

int main(int argc, char **argv)
{
    int studentsCount;
    ReadArguments(argc, argv, &studentsCount);         // ustawia student count na podana liczbe lub domyslna wartosc
    yearCounters_t counters = {.values = {0, 0, 0, 0}, // tu wystarczy .values = {0}
                               .mxCounters = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
                                              PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER}};
    // for (int i = 0; i < 4; i++)
    // HANDLE_ERR(pthread_mutex_init(&counters.mxCounters[i], NULL));
    // i potem na koncu znowu petla pthread_mutex_destroy(&counters.mxCounters[i]);

    studentsList_t studentsList; // przechowuje dane wszystkich studentow
    studentsList.count = studentsCount;
    studentsList.present = studentsCount;
    HANDLE_ERR(pthread_mutex_init(&studentsList.mxList, NULL));                       // MUSZE GO POTEM ZWOLNIC
    studentsList.thStudents = (pthread_t *)malloc(sizeof(pthread_t) * studentsCount); // tablica ID watkow studentow
    studentsList.removed = (bool *)malloc(sizeof(bool) * studentsCount);              // tablica booli (ktory student zostal juz wyjebany)
    studentsList.graduated = malloc(sizeof(bool) * studentsCount);
    studentArgs_t *threadArgs = malloc(sizeof(studentArgs_t) * studentsCount); // tablica paczek danych studenta

    if (!studentsList.thStudents || !studentsList.removed || !studentsList.graduated || !threadArgs)
        ERR("Failed to allocate memory!");

    for (int i = 0; i < studentsCount; i++)
    {
        studentsList.removed[i] = false;
        studentsList.graduated[i] = false;
        threadArgs[i].pYearCounters = &counters;
        threadArgs[i].pStudentsList = &studentsList;
        threadArgs[i].id = i;
    }

    for (int i = 0; i < studentsCount; i++)
        HANDLE_ERR(pthread_create(&studentsList.thStudents[i], NULL, student_life, &threadArgs[i])); // powoluje do zycia watki
    // w kazdym odpala sie funkcja student_life z parametrami (tablica values i mutexami dla tej tablicy licznikow)

    srand(time(NULL));
    timespec_t start, current;                 // czas rozpoczecia petli i aktualny czas sprawdzany w kolejnych obrotach petli
    if (clock_gettime(CLOCK_REALTIME, &start)) // przekazuje aktualny czas do zmiennej start
        ERR("Failed to retrieve time!");
    do
    {
        msleep(rand() % 201 + 100);                  // losowa liczba milisekund do odczekania (od 100ms do 300ms)
        if (clock_gettime(CLOCK_REALTIME, &current)) // sprawdza aktualny czas
            ERR("Failed to retrieve time!");
        kick_student(&studentsList); // wyrzuca losowego studenta (cala logika wyrzucania jest w funkcji)
    } while (ELAPSED(start, current) < 4.0); // powtarza to wszystko przez 4 sekundy

    for (int i = 0; i < studentsCount; i++) // czekamy na zakonczenie wszystkich watkow po kolei
        HANDLE_ERR(pthread_join(studentsList.thStudents[i], NULL));

    printf(" First year: %d\n", counters.values[0]);
    printf("Second year: %d\n", counters.values[1]);
    printf(" Third year: %d\n", counters.values[2]);
    printf("  Engineers: %d\n", counters.values[3]);
    printf("     Kicked: %d\n", studentsCount - counters.values[3]);

    free(studentsList.removed);
    free(studentsList.graduated);
    free(studentsList.thStudents);
    free(threadArgs);
    pthread_mutex_destroy(&studentsList.mxList);
    exit(EXIT_SUCCESS);
}

void ReadArguments(int argc, char **argv, int *studentsCount)
{
    *studentsCount = DEFAULT_STUDENT_COUNT; // ustawia od razu na domyslna wartosc
    if (argc >= 2)
    {
        *studentsCount = atoi(argv[1]);
        if (*studentsCount <= 0)
        {
            printf("Invalid value for 'studentsCount'");
            exit(EXIT_FAILURE);
        }
    }
}

void *student_life(void *voidArgs)
{
    pthread_setcanceltype(PTHREAD_CANCEL_DEFERRED, NULL); // odroczony tryb anulowania watku
    // czyli watek sie zcanceluje, jesli dotrze do punktu anulowania

    studentArgs_t *sArgs = voidArgs;

    argsModify_t args;                         // tu mam dodatkowo aktualny rok studenta
    args.pYearCounters = sArgs->pYearCounters; // tu mam te liczniki i ich mutexy
    for (args.year = 0; args.year < 3; args.year++)
    {
        increment_counter(&args);                       // student bezpiecznie zapisuje sie na dany rok
        pthread_cleanup_push(decrement_counter, &args); // bezpiecznie sprzata jesli wyjebia studenta
        msleep(1000);                                   // dopiero to jest punkt anulowania!!! wczesniej mi tego watku nie anuluje
        // jesli zostal wyjebany, to tutaj program sam posprzata po watku i z niego wyjdzie
        pthread_cleanup_pop(1); // student znika z licznika tego roku, zeby przejsc do nastepnego
        // wykonuje po prostu decrement_counter(&args);
        // tutaj musi byc pop, bo bez pop program sie nie skompiluje (jak jest push, to musi byc pop i kropka)
    }

    pthread_mutex_lock(&sArgs->pStudentsList->mxList);
    if (!sArgs->pStudentsList->removed[sArgs->id]) // upewniamy się, że nikt go w ostatniej mikrosekundzie nie wyrzucił
    {
        sArgs->pStudentsList->graduated[sArgs->id] = true;
        sArgs->pStudentsList->present--; // przestaje byc aktywnym studentem
        increment_counter(&args);        // dopisuje sie do inzynierow (args.year == 3)
    }
    pthread_mutex_unlock(&sArgs->pStudentsList->mxList);

    return NULL;
}

void increment_counter(argsModify_t *args)
{
    pthread_mutex_lock(&(args->pYearCounters->mxCounters[args->year]));
    args->pYearCounters->values[args->year] += 1;
    pthread_mutex_unlock(&(args->pYearCounters->mxCounters[args->year]));
}

void decrement_counter(void *_args)
{
    argsModify_t *args = _args; // odzyskuje typ, bo cleanup_push go zabiera
    pthread_mutex_lock(&(args->pYearCounters->mxCounters[args->year]));
    args->pYearCounters->values[args->year] -= 1;
    pthread_mutex_unlock(&(args->pYearCounters->mxCounters[args->year]));
}

void msleep(UINT milisec) // zmienia liczbe milisekund na strukture timespec
{
    time_t sec = (int)(milisec / 1000); // liczba pelnych sekund
    milisec = milisec - (sec * 1000);   // liczba pozostalych milisekund
    timespec_t req = {0};               // tworzy wyzerowana strukture timespec
    req.tv_sec = sec;                   // wpisuje pelne sekundy
    req.tv_nsec = milisec * 1000000L;   // wymusza stala typu long (nwm po co, niewazne wsm)
    if (nanosleep(&req, &req))          // usypia biezacy watek na ten czas
        ERR("nanosleep");
}

void kick_student(studentsList_t *studentsList)
{
    int idx;
    pthread_mutex_lock(&studentsList->mxList);
    if (studentsList->present == 0) // wszyscy studenci zostali wyjebani
    {
        pthread_mutex_unlock(&studentsList->mxList);
        return;
    }

    do
    {
        idx = rand() % studentsList->count;
    } while (studentsList->removed[idx] || studentsList->graduated[idx]); // losuje dopoki nie wylosuje mi studenta, ktory jeszcze nie wylecial

    pthread_cancel(studentsList->thStudents[idx]); // wysyla zadanie anulowania do tego watku
    studentsList->removed[idx] = true;             // ustawiam flage, ze go wyjebali
    studentsList->present--;                       // zmniejszam liste obecnych studentow
    pthread_mutex_unlock(&studentsList->mxList);
}