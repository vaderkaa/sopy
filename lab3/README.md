# LAB3

# WĄTKI

### Idea wątku

Wątek to niezależny strumień wykonania kodu wewnątrz tego samego procesu (jak współlokatorzy w jednym mieszkaniu). Wątki współdzielą pamięć globalną, stertę (`malloc`) i deskryptory plików, ale każdy ma własny stos (zmienne lokalne), licznik rozkazów, maskę sygnałów oraz identyfikator tid (`pthread_t`).

### `man 3p pthread_create`

```C
int pthread_create(pthread_t *restrict thread,
                   const pthread_attr_t *restrict attr,
                   void *(*start_routine)(void*),
                   void *restrict arg);
```

* **Identyfikator wątku zostanie zapisany do pierwszego argumentu** - wartość zwracana przez `pthread_create` niesie informacje jedynie o poprawnym wykonaniu funkcji lub błędzie! Funkcje `pthread_*` zwracają kod błędu bezpośrednio (0 = sukces), **nie ustawiają `errno`** (stąd makro `HANDLE_ERR` zamiast `ERR`).

* Drugi argument pozwala wyspecyfikować atrybuty wątku (`man 3p pthread_attr_destroy` i `man -k pthread_attr_set` - wyświetla listę wszystkich funkcji, którymi ustawia się konkretne atrybuty wątku). Przekazując `NULL` ustawimy **domyślne wartości** artybutów.

* Trzecim argumentem pthread_create jest wskaźnik na funkcję o sygnaturze `void *function(void *args)`, która będzie wykonywana przez nowoutworzony wątek.

* Ostatni argument służy do przekazania argumentów do funkcji. Jest typu `void*`, co w C oznacza **wskaźnik o nieustalonym typie** - na cokolwiek. Żeby go użyć musimy zrzutować go właściwy typ.

**Jak to wygląda w kodzie krok po kroku?**

1. Deklarujesz zmienną typu `pthread_t` (na początek jest pusta / niezainicjalizowana): `pthread_t tid;`
2. Przekazujesz jej adres (`&tid`) jako pierwszy argument: `pthread_create(&tid, NULL, moja_funkcja, NULL);`
3. Co dalej robisz z tą zmienną tid (jak „coś z tego wyjąć”)? Używasz go wyłącznie jako uchwytu, który przekazujesz dalej do innych funkcji z rodziny `pthread_*` np. `pthread_join(tid, NULL);` lub `pthread_kill(tid, SIGUSR1);`

**Kończenie wątku (`return` vs `pthread_exit` vs `main`)**

`return wynik;` w funkcji wątku (lub wywołanie `pthread_exit(wynik);` w dowolnym miejscu) kończy tylko ten jeden wątek i przekazuje wskaźnik wynik na zewnątrz. **Nigdy nie zwracaj adresu zmiennej lokalnej wątku** – jego stos znika po zakończeniu. Wyjątek to `main()`: wyjście z `main()` (przez `return` lub `exit()`) **zabija cały proces** i wszystkie działające wątki.

**Dziediczenie sygnałów**

Nowy wątek dziedziczy po rodzicu maskę blokowanych sygnałów, ale nie dziedziczy sygnałów, które już przyszły i czekają w kolejce.

### `man 3p pthread_join`

`pthread_join` zatrzymuje (blokuje) wątek, który go wywołuje (najczęściej `main`), dopóki konkretny wątek o identyfikatorze `thread` nie zakończy pracy.

```C
int pthread_join(pthread_t thread, void **value_ptr);
```

* **`thread` (1. argument):** Konkretny identyfikator wątku (wartość zmiennej `pthread_t`, bez `&`), na który chcesz poczekać. Jeśli ten wątek już zdążył skończyć pracę wcześniej, `pthread_join` nie blokuje, tylko od razu odbiera wynik i idzie dalej. To znaczy, że funkcja sprawdza stan wątku o podanym tid i ma dwie ścieżki:

  **Scenariusz 1: Wątek nadal pracuje**   
  System usypia wątek wywołujący (np. `main`) i zdejmuje go z procesora. Gdy wątek tid w końcu dojdzie do return, system budzi `main`, przekazuje mu wynik i dopiero wtedy kasuje rekord kontrolny wątku tid.

  **Scenariusz 2: Wątek już czeka w „poczekalni”**   
  `pthread_join` widzi flagę „już zakończony”, więc w ogóle nie usypia `main` – po prostu od razu kopiuje zapisany wcześniej wskaźnik `void*` do Twojej zmiennej wynik, sprząta ten mały rekord z pamięci systemu i natychmiast zwraca 0 (program idzie dalej bez żadnego przestoju).

* **`value_ptr` (2. argument):** Adres wskaźnika `void*` (stąd dwie gwiazdki `void**`), pod którym funkcja zapisze wynik zwrócony przez wątek (to, co wątek oddał w `return wynik;` lub `pthread_exit(wynik)`). Jeśli wątek niczego nie zwraca (albo wynik Cię nie obchodzi), podajesz po prostu `NULL`.

* **Wartość zwracana:** `0` przy sukcesie, albo kod błędu (dlatego w tutorialu owijają to w makro `HANDLE_ERR`).

**Dlaczego `void**`? (Mechanizm przekazywania wyniku)**

Skoro funkcja wątku zwraca wskaźnik typu `void*`, to żeby `pthread_join` mogło wpisać ten wskaźnik do Twojej zmiennej lokalnej w `main()`, musi dostać **adres tego wskaźnika** – czyli wskaźnik na wskaźnik (`void**`).

**Wariant A:** Wątek zwraca wynik (np. liczbę)

* W funkcji wątku alokujesz pamięć na wynik na stercie i zwracasz wskaźnik:
```C
void* watek(void* arg) {
    int* wynik = malloc(sizeof(int));
    *wynik = 42;
    return wynik; // zwraca void* (adres liczby 42 na stercie)
}
```
* W `main()` deklarujesz pusty wskaźnik i podajesz jego adres (`&`) z rzutowaniem na `(void**)`:
```C
int* odebrany_wynik = NULL;
pthread_join(tid, (void**)&odebrany_wynik);

printf("Wątek policzył: %d\n", *odebrany_wynik); // wypisze 42
free(odebrany_wynik); // musisz zwolnić pamięć zaalokowaną w wątku!
```

**Wariant B:** Wątek nic nie zwraca (tylko modyfikuje wspólną strukturę)

* Podajesz `NULL` jako drugi argument:
```C
pthread_join(tid, NULL);
```

**Co dzieje się „pod spodem” w systemie?**

* **Sprzątanie zasobów wątku:** Dopóki nie wywołasz `pthread_join` na zwykłym (nie-`detached`) wątku, po jego zakończeniu w systemie zostaje jego „szkielet” (podobnie jak proces *zombie* przed `wait()`), przechowujący kod wyjścia. `pthread_join` odbiera wynik i zwalnia te struktury systemowe.
* **Brak odpowiednika `wait(NULL)`:** Nie da się napisać „poczekaj na którykolwiek wątek, który skończy pierwszy”. Jeśli masz tablicę `k` wątków, robisz po prostu pętlę `for` po wszystkich identyfikatorach `tid[i]` po kolei. Jeśli wątek nr 2 skończy wcześniej niż nr 0, nic się nie dzieje – poczeka na swoją kolej w pętli, a gdy pętla do niego dojdzie, `pthread_join` zwróci natychmiast.
* **Zasada „jeden raz”:** Na jednym wątku można wywołać `pthread_join` **tylko raz** i tylko wtedy, gdy wątek nie jest typu `detached`. Drugie wywołanie na tym samym `tid` to błąd / *Undefined Behavior*.

### `man 3p pthread_attr_destroy`

```C
#include <pthread.h>

int pthread_attr_destroy(pthread_attr_t *attr);
int pthread_attr_init(pthread_attr_t *attr);
```

**Wartość zwracana:** `0` przy sukcesie, w przeciwnym razie numer błędu (nie ustawiają `errno`, nie zwracają `EINTR`).

**Przykład użycia**

```C
pthread_attr_t attr;
pthread_attr_init(&attr);
pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

pthread_create(&tid, &attr, funkcja_watku, arg);

pthread_attr_destroy(&attr); // można zniszczyć od razu po pthread_create() – wątek ma już kopię ustawień
```

**Na co uważać?**

* **Kolejność i ponowne użycie:** Nie wolno wywołać `pthread_attr_init()` na już zainicjalizowanym obiekcie (Undefined Behavior / błąd `EBUSY`) ani `pthread_attr_destroy()` na niezainicjalizowanym (Undefined Behavior / błąd `EINVAL`). Zniszczony obiekt można jednak zainicjalizować ponownie przez `pthread_attr_init()`.
* **Zakaz użycia po zniszczeniu:** Odwoływanie się do obiektu `attr` po `pthread_attr_destroy()` (bez ponownego init) to Undefined Behavior.
* **Współdzielenie:** Jeden zainicjalizowany obiekt `attr` można bezpiecznie przekazać do wielu wywołań `pthread_create()` naraz (np. w pętli).
* **Błędy:** `pthread_attr_init()` może zwrócić `ENOMEM` przy braku pamięci.

### `man 3p pthread_attr_getdetachstate`

```C
#include <pthread.h>

int pthread_attr_getdetachstate(const pthread_attr_t *attr,
                                int *detachstate);
int pthread_attr_setdetachstate(pthread_attr_t *attr, int detachstate);
```

**Wartość zwracana:** `0` przy sukcesie, w przeciwnym razie numer błędu (brak `EINTR`).

Ustawiają lub odczytują stan odłączenia wątku (*detachstate*) w obiekcie atrybutów `pthread_attr_t`.

* `int pthread_attr_setdetachstate(pthread_attr_t *attr, int detachstate)` – ustawia tryb tworzonego wątku:
  * `PTHREAD_CREATE_JOINABLE` (domyślny) – zwykły wątek, na który trzeba wywołać `pthread_join()`.
  * `PTHREAD_CREATE_DETACHED` – wątek odłączony (sam zwalnia zasoby po zakończeniu).
* `int pthread_attr_getdetachstate(const pthread_attr_t *attr, int *detachstate)` – odczytuje aktualny stan z `attr` do zmiennej pod adresem `detachstate`.

**Na co uważać?**

* **Zakaz `join`/`detach`:** Na wątku utworzonym jako `PTHREAD_CREATE_DETACHED` nie wolno wywoływać `pthread_join()` ani `pthread_detach()`.
* **Inicjalizacja i błędy:** Przekazanie niezainicjalizowanego `attr` to *Undefined Behavior* (lub `EINVAL`), a podanie innej wartości niż dwie powyższe stałe zwraca błąd `EINVAL`.

### `man 3p pthread_detach`

```C
#include <pthread.h>

int pthread_detach(pthread_t thread);
```

**Wartość zwracana:** Tak jak wszystkie funkcje z biblioteki pthread: zwraca 0, gdy się uda, albo numer błędu bezpośrednio przez `return` (nie ustawia `errno`).

* Mówisz systemowi operacyjnemu: „Nie będę robić `pthread_join` na tym wątku – jak tylko skończy pracę, od razu posprzątaj po nim całą pamięć (stos i deskryptor)”.
Dzięki temu **wątek po zakończeniu nie trafia do tej „poczekalni” z wynikiem, tylko znika czysto z systemu bez wycieku pamięci.**
Wątek może też wywołać ją sam na sobie w swojej własnej funkcji: `pthread_detach(pthread_self());`.
* Nazwa detach (odłącz) może mylić, ale ta funkcja w żaden sposób nie przerywa ani nie zabija działającego wątku. Wątek pracuje sobie dalej tak jak pracował – zmienia się tylko sposób jego sprzątania w momencie, gdy sam dojdzie do `return`.
* `pthread_detach(tid)` można wywołać tylko na wątku, który jest aktualnie `joinable` (czyli zwykłym).

### `man 3p pthread_self`

```C
#include <pthread.h>

pthread_t pthread_self(void);
```

Funkcja `pthread_self()` zwraca identyfikator (`pthread_t`) wątku, który aktualnie ją wywołuje.

**Wartość zwracana:** The `pthread_self()` function shall always be successful and no return value is reserved to indicate an error.

# MUTEXY

### `man 3p pthread_mutex_destroy` i init

```C
#include <pthread.h>

int pthread_mutex_destroy(pthread_mutex_t *mutex);
int pthread_mutex_init(pthread_mutex_t *restrict mutex,
                       const pthread_mutexattr_t *restrict attr);
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
```

* `int pthread_mutex_init(pthread_mutex_t *restrict mutex, const pthread_mutexattr_t *restrict attr)`
  * **Przyjmuje:** wskaźnik na mutex (`mutex`) oraz wskaźnik na obiekt jego atrybutów (`attr` — zazwyczaj `NULL`, co oznacza ustawienia domyślne).
  * **Alternatywa statyczna:** dla domyślnych atrybutów zamiast funkcji można użyć makra `pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;` (nie wykonuje ono jednak sprawdzania błędów).
* `int pthread_mutex_destroy(pthread_mutex_t *mutex)`
  * **Przyjmuje:** wskaźnik na zainicjalizowany, odblokowany mutex (`mutex`) i przenosi go w stan niezainicjalizowany.
* **Zwracają (obie funkcje):** `0` przy sukcesie, w przeciwnym razie numer błędu (nie ustawiają `errno`, nigdy nie zwracają `EINTR`).

**Na co uważać?**

* **Niszczenie tylko w spoczynku:** Można zniszczyć wyłącznie odblokowany mutex. Próba zniszczenia mutexa zablokowanego, takiego, który inny wątek właśnie próbuje zablokować (`lock`) lub używa go w `pthread_cond_wait()`/`pthread_cond_timedwait()`, to *Undefined Behavior* (lub błąd `EBUSY`).
* **Brak podwójnej inicjalizacji:** Ponowne wywołanie `pthread_mutex_init()` na już zainicjalizowanym mutexie to *Undefined Behavior* (`EBUSY`). Zniszczony mutex można jednak zainicjalizować ponownie.
* **Zakaz użycia po zniszczeniu:** Wywołanie `pthread_mutex_destroy()` na niezainicjalizowanym mutexie lub odwoływanie się do niego po zniszczeniu to *Undefined Behavior* (`EINVAL`).
* **Kody błędów `init`:** `EAGAIN` (brak zasobów systemowych innych niż pamięć), `ENOMEM` (brak pamięci), `EPERM` (brak uprawnień), `EINVAL` (błędna konfiguracja atrybutów `attr`).

### `man 3p pthread_mutexattr_destroy`

```C
#include <pthread.h>

int pthread_mutexattr_destroy(pthread_mutexattr_t *attr);
int pthread_mutexattr_init(pthread_mutexattr_t *attr);
```

Funkcje do inicjalizacji i niszczenia obiektu atrybutów mutexa (`pthread_mutexattr_t`), przekazywanego jako 2. argument do `pthread_mutex_init()` (np. gdy mutex ma być współdzielony między procesami przez `PTHREAD_PROCESS_SHARED` lub rekurencyjny).

* `int pthread_mutexattr_init(pthread_mutexattr_t *attr)`
  * **Przyjmuje:** wskaźnik na obiekt atrybutów `attr` i wypełnia go wartościami domyślnymi.
* `int pthread_mutexattr_destroy(pthread_mutexattr_t *attr)`
  * **Przyjmuje:** wskaźnik na zainicjalizowany obiekt atrybutów `attr` i przenosi go w stan niezainicjalizowany.
* **Zwracają (obie funkcje):** `0` przy sukcesie, w przeciwnym razie kod błędu (`init` zwraca `ENOMEM` przy braku pamięci; nigdy nie zwracają `EINTR`).

**Na co uważać?**

* **Niezależność od mutexa:** Po użyciu `attr` w `pthread_mutex_init()` można go od razu zniszczyć (`pthread_mutexattr_destroy`) — nie wpływa to na już utworzone mutexy.
* **Brak podwójnej inicjalizacji i użycia po zniszczeniu:** Wywołanie `init` na już zainicjalizowanym obiekcie, `destroy` na niezainicjalizowanym lub odwoływanie się do zniszczonego obiektu (bez ponownego `init`) to *Undefined Behavior* (lub `EINVAL`).

### `man 3p pthread_mutex_lock`

```C
#include <pthread.h>

int pthread_mutex_lock(pthread_mutex_t *mutex);
int pthread_mutex_trylock(pthread_mutex_t *mutex);
int pthread_mutex_unlock(pthread_mutex_t *mutex);
```

Mutex (*Mutual Exclusion*) chroni współdzielone dane przed wyścigiem (*data race*), wpuszczając do sekcji krytycznej tylko jeden wątek naraz.

* `int pthread_mutex_lock(pthread_mutex_t *mutex)` – zajmuje mutex; jeśli jest zajęty przez inny wątek, usypia bieżący wątek do czasu jego zwolnienia.
* `int pthread_mutex_trylock(pthread_mutex_t *mutex)` – nieblokująca wersja `lock`: jeśli mutex jest zajęty, nie usypia wątku, tylko od razu zwraca błąd `EBUSY`.
* `int pthread_mutex_unlock(pthread_mutex_t *mutex)` – zwalnia mutex i budzi jeden z czekających wątków.
* **Wartość zwracana:** `0` przy sukcesie, w przeciwnym razie kod błędu (nigdy nie zwracają `EINTR`). Na labach SOP nie sprawdza się błędów dla `lock`/`unlock` (sprawdza się tylko dla `trylock`).

**Złote zasady (na co uważać)**

* **Kiedy używać:** Gdy min. 2 wątki mają dostęp do tej samej pamięci i co najmniej jeden ją modyfikuje (przy samym odczycie lub rozłącznych fragmentach tablicy mutex jest zbędny).
* **Krótka sekcja krytyczna:** Między `lock` a `unlock` trzymaj tylko operacje na współdzielonej pamięci, żeby nie blokować równoległości.
* **Zakaz ponownego `lock` i cudzego `unlock`:** Domyślny mutex zablokowany 2 razy przez ten sam wątek powoduje *deadlock* (zakleszczenie) lub *UB*, a `unlock` z innego wątku niż właściciel to *UB*.
* **Nie kopiować:** Mutex musi leżeć w jednym miejscu w pamięci (przekazuj go przez wskaźnik `&mx`, nigdy przez wartość).

### WAŻNY WNIOSEK O SPRZĄTANIU MUTEXÓW

Jeśli tworzysz wątki jako **joinable** i czekasz na nie przez `pthread_join()`, to po pętli join musisz posprzątać (`free + pthread_mutex_destroy`), bo masz pewność, że żaden wątek już nie żyje. Jeśli używasz **detached** i kończysz cały proces od razu po zakończeniu zadań, **nie niszczysz zasobów** współdzielonych na ślepo przed `exit()`.

# SYGNAŁY

### `man 3p signal`

**Idea sygnałów**
Sygnały to asynchroniczne „powiadomienia” od jądra lub innego procesu, które przerywają wątek, by poinformować go o jakimś zdarzeniu (np. `Ctrl+C`, błąd pamięci czy prośba o zamknięcie).

**Zasady w wielowątkowości:**

* **Reakcja (dyspozycja)** na sygnał jest wspólna dla całego procesu (ustawiana przez `sigaction`).
* **Maska blokowania** jest osobna dla każdego wątku (`pthread_sigmask`) i dziedziczona przy tworzeniu nowych wątków.
* Sygnał wysłany do procesu trafia do **jednego losowego wątku**, który nie ma go zablokowanego.
* **Złoty wzorzec na SOP:** blokujesz sygnały we wszystkich wątkach, a w jednym dedykowanym wątku odbierasz je synchronicznie funkcją `sigwait()`.

**Najważniejsze sygnały:**

* `SIGINT` (2) – przerwanie z klawiatury (`Ctrl+C`), domyślnie zabija proces (`Term`).
* `SIGTERM` (15) – grzeczna prośba o zakończenie programu (`Term`).
* `SIGKILL` (9) i `SIGSTOP` (19) – bezwzględne zabicie / zatrzymanie procesu; **nie da się ich zablokować, przechwycić ani zignorować**.
* `SIGUSR1` (10) / `SIGUSR2` (12) – puste sygnały do własnego użytku programisty (domyślnie `Term`).
* `SIGALRM` (14) – budzik z `alarm()` (`Term`).
* `SIGSEGV` (11) – błąd dostępu do pamięci (`Core`).
* `SIGPIPE` (13) – zapis do potoku/gniazda bez czytelnika (`Term`).
* `SIGCHLD` (17) – proces potomny zakończył działanie (domyślnie ignorowany – `Ign`).

**Kolejkowanie i przerywanie funkcji (`EINTR`):**

* **Sygnały standardowe (`1`–`31`)** działają jak flaga (nie kolejkują się) — jeśli ten sam sygnał przyjdzie 5 razy pod blokadą, po odblokowaniu wątek dostanie go tylko raz, a kolejność różnych sygnałów jest losowa.
* **Sygnały real-time (`SIGRTMIN+n`)** trafiają do kolejki — dojdą wszystkie w kolejności wysłania (od najniższego numeru).
* **Błąd `EINTR`:** jeśli w trakcie czekania na blokującej funkcji (np. `read`, `poll`, `nanosleep`) wątek dostanie sygnał obsługiwany handlerem, funkcja ta przerywa czekanie i zwraca `-1` z `errno == EINTR` (informacja, że czekanie przerwał sygnał, a nie błąd sprzętu).

### `man 3p kill`

```C
#include <signal.h>

int kill(pid_t pid, int sig);
```

* Argument `pid` określa, do którego procesu lub grupy procesów kierowany jest sygnał:
  * `pid > 0` - sygnał jest wysyłany do procesu o PID równym pid
  * `pid = 0` - sygnał wysyłany jest do procesów należących do grupy procesów nadawcy (nadawca również otrzymuje sygnał)
  * `pid = -1` - sygnał wysyłany do wszystkich procesów, do których nadawca ma uprawnienia (w tym do samego siebie)
  * `pid < -1` - sygnał wysyłany jest do procesów o identyfikatorze grupy równym co do modułu pid
* Argument `sig` specyfikuje jaki sygnał powinien być wysłany. Może on przyjmować następujące wartości:
  * numer sygnału - najlepiej przekazać jako jedno z makr zdefiniowanych w pliku nagłówkowym `<signal.h>` jak np. `SIGTERM`, `SIGKILL` czy `SIGUSR1`.
  * wartość zero - w takim przypadku żaden sygnał nie zostanie wysłany, a jedynie zajdzie sprawdzenie potencjalnych błędów wykonania funkcji.
* **Funkcja zwraca** 0 w przypadku poprawnego wykonania. W przeciwnym wypadku zwracana jest wartość -1 i ustawiana jest odpowiednia wartość zmiennej `errno`.

### `man 3p pthread_kill`

```C
#include <signal.h>

int pthread_kill(pthread_t thread, int sig);
```

Używając jej tylko wybrany wątek otrzymuje dany sygnał. Jeśli go blokuje, otrzyma go od razu po zdjęciu blokady.

### `man 3p pthread_sigmask`

```C
#include <signal.h>

int pthread_sigmask(int how, const sigset_t *restrict set,
                    sigset_t *restrict oset);
int sigprocmask(int how, const sigset_t *restrict set,
                sigset_t *restrict oset);
```

W programie wielowątkowym do ustawienia maski sygnałów należy użyć funkcji pthread_sigmask, która ustawia maskę sygnałów lokalną dla danego wątku. **Wątki dziedziczą maskę sygnałów po wątku, który je utworzył.**

* `how` typu int określa w jaki sposób nowa maska ma wpłynąć na aktualną maskę. Dostępne opcje:
  * `SIG_BLOCK` - wynikowa maska sygnałów jest sumą zbiorów maski wskazanej przez set i aktualnej maski sygnałów (określamy jakie sygnały chcemy dodać do maski).
  * `SIG_SETMASK` - wynikowa maska sygnałów jest maską sygnałów wskazywaną przez set.
  * `SIG_UNBLOCK` - wynikowa maska sygnałów jest przecięciem aktualnej maski i dopełnieniem zbioru maski wskazanej przez set (Określamy jakie sygnały chcemy usunąć z maski).
* `set` typu `const sigset_t *` to wskaźnik na maskę, na podstawie której chcemy modyfikować poprzednią maskę.
* `oset` typu `sigset_t *` jest wskaźnikiem na obiekt do którego chcemy zapisać maskę sygnałów sprzed edycji.

**Przykład**

```C
sigset_t mask, oldmask;
sigemptyset(&mask);
sigaddset(&mask, SIGUSR1);
pthread_sigmask(SIG_BLOCK, &mask, &oldmask);
// spowoduje dodanie SIGUSR1 do listy blokowanych sygnałów w aktualnym wątku.
```

### `man 3p sigwait`

```C
#include <signal.h>

int sigwait(const sigset_t *restrict set, int *restrict sig);
```

W pierwszym parametrze umieszczamy zestaw sygnałów na które chcemy czekać. Powinny być one zablokowane w danym wątku. Drugi parametr sig jest wyjściowy - zostanie tam umieszczony numer sygnału który przerwał wywołanie sigwait.

**Przykład**

```C
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <errno.h>

static sigset_t signal_mask; // zbiór sygnałów, które blokujemy i na które czekamy

void *signal_thread(void *arg)
{
    int sig_caught; // tutaj sigwait wpisze numer odebranego sygnału
    int rc;

    // Usypia ten wątek i czeka, aż przyjdzie któryś z ZABLOKOWANYCH sygnałów z signal_mask.
    // Zablokowany sygnał nie zabija procesu, tylko siedzi "w poczekalni" (pending) –
    // sigwait bezpiecznie zdejmuje go z tej poczekalni jako zwykłą liczbę int.
    rc = sigwait(&signal_mask, &sig_caught);
    if (rc != 0) {
        // obsługa błędu
    }

    // To jest zwykły kod wątku (a nie signal handler!), więc tu LEGALNIE i bezpiecznie
    // możesz używać mutexów, printf(), malloc(), ustawiać flagę stop = 1 itp.
    switch (sig_caught)
    {
    case SIGINT: // przyszedł Ctrl+C
        // np. blokujesz mutex, ustawiasz flagę końca pracy, odblokowujesz mutex
        break;
    case SIGTERM: // przyszedł kill
        // obsługa zamknięcia
        break;
    default:
        fprintf(stderr, "\nUnexpected signal %d\n", sig_caught);
        break;
    }
    return NULL;
}

int main(int argc, char *argv[])
{
    pthread_t sig_thr_id; // ID dedykowanego wątku od sygnałów
    int rc;

    // 1. Tworzymy pusty zestaw i wrzucamy do niego sygnały, które chcemy przejąć
    sigemptyset(&signal_mask);
    sigaddset(&signal_mask, SIGINT);
    sigaddset(&signal_mask, SIGTERM);

    // 2. BLOKUJEMY te sygnały w main() ZANIM powstaną jakiekolwiek inne wątki!
    // Nowe wątki dziedziczą maskę po wątku tworzącym, więc żaden wątek roboczy
    // nie zostanie przypadkowo przerwany w środku pracy (np. podczas trzymania mutexa).
    rc = pthread_sigmask(SIG_BLOCK, &signal_mask, NULL);
    if (rc != 0) {
        // obsługa błędu
    }

    // 3. Odpalamy jeden specjalny wątek, który będzie wyłapywał te sygnały przez sigwait()
    rc = pthread_create(&sig_thr_id, NULL, signal_thread, NULL);
    if (rc != 0) {
        // obsługa błędu
    }

    // 4. Tutaj normalnie tworzysz wątki robocze i robisz resztę programu –
    // wszystkie mają już zablokowane SIGINT i SIGTERM
    ...
}
```

**Zasada zwalniania zasobów (LIFO — odwrotna kolejność niż tworzenie):**

Sprzątasz dokładnie od końca, żeby żaden żywy wątek nie odwołał się do zniszczonego mutexa ani zwolnionej pamięci:

1. **Najpierw wątki (`pthread_join`)** – czekasz, aż wszystkie wątki skończą pracę (nikt już nie używa mutexów ani danych).
2. **Potem mutexy (`pthread_mutex_destroy`)** – demontujesz zamki (szczególnie ważne, gdy mutex siedzi wewnątrz struktury z `malloc`, żeby nie zrobić *use-after-free*).
3. **Na końcu pamięć i maski (`free`, `pthread_sigmask`)** – oddajesz pamięć systemowi i przywracasz starą maskę sygnałów (`SIG_SETMASK`).

*(Uwaga: mutex w chwili `pthread_mutex_destroy` musi być odblokowany, a przy statycznym `PTHREAD_MUTEX_INITIALIZER` wywoływanie `destroy` nie jest wymagane.)*

### `man 3p pthread_cancel`

```C
#include <pthread.h>

int pthread_cancel(pthread_t thread);
```

**Thread-safe:** funkcja bezpieczna do wywołania z wielu wątków naraz (nie używa wspólnych zmiennych statycznych/globalnych). Unikaj: `rand()`, `strerror()`, `strtok()`, `localtime()` — używaj wersji z `_r`.   
**Asynchronous cancelability:** natychmiastowe zabicie wątku przez `pthread_cancel` w losowym miejscu (niebezpieczne przy mutexach i malloc; bezpieczne są tylko 3 funkcje `pthread_cancel*`).   
**Cancelation points:** wyznaczone funkcje (np. read, write, sleep, poll, sem_wait, pthread_join, sigwait, pthread_testcancel), w których wątek z domyślnym (odroczonym) trybem anulowania sprawdza `pthread_cancel` i kończy działanie.

### Cleanup handlers (`pthread_cleanup_push` / `pthread_cleanup_pop`)

* **Po co są:** W C nie ma bloku `finally` — jeśli wątek zostanie anulowany (`pthread_cancel`) lub zakończy się przez `pthread_exit()`, nie wykona kodu po punkcie anulowania (zostawi zamknięty mutex lub wyciek pamięci).
* **`pthread_cleanup_push(fn, arg)`:** Odkłada funkcję `fn(arg)` na prywatny stos sprzątania wątku (LIFO — ostatnia dodana wykona się pierwsza).
* **`pthread_cleanup_pop(execute)`:** Zdejmuje funkcję ze stosu. Jeśli `execute != 0` (np. `1`), dodatkowo ją wykonuje; jeśli `0`, tylko usuwa ze stosu bez wywołania.
* **Kiedy odpala się sprzątanie:** Przy `pthread_cancel()`, gdy dojdzie do punktu anulowania, przy `pthread_exit()` oraz przy `pthread_cleanup_pop(1)` (nie odpala się przy zwykłym `return`!).
* **Zasada składniowa:** `push` i `pop` to makra otwierające `{` i zamykające `}` — muszą występować parami w tym samym bloku i nie wolno wyskakiwać ze środka przez `return`, `break`, `continue` ani `goto`.

### `man 3p pthread_cleanup_push` i `man 3p pthread_cleanup_pop`

```C
#include <pthread.h>

void pthread_cleanup_pop(int execute);
void pthread_cleanup_push(void (*routine)(void*), void *arg);
```

Przy zakończeniu wątku wszystkie funkcje czyszczące zostaną wywołane w odwrotnej kolejności niż były dodawane.   
Funkcje czyszczące mogą być też usunięte przez wywołanie `void pthread_cleanup_pop(int execute)`. Ciekawostką jest tutaj argument `execute`, który pozwala **wywołać usuwaną funkcję przed usunięciem**, jeśli nie jest zerem.   
**Na każde wywołanie `pthread_cleanup_push` musi przypadać odpowiadające mu `pthread_cleanup_pop`.**

Na anulowane wątki możemy czekać używając `pthread_join`. Jeśli wątek został anulowany wskaźnik przekazany jako `value_ptr` zostanie ustawiony na `PTHREAD_CANCELED`.

### Czas i zegary (`man 7 time`, `man 3p clock_getres`)

* **Real time vs CPU time:** `Real time` to rzeczywisty czas zegarowy (leci też podczas `sleep`), a `Process/Thread time` to czas faktycznego użycia procesora.
* **`struct timespec`:** Struktura czasu o rozdzielczości nanosekundowej (`time_t tv_sec` — sekundy, `long tv_nsec` — nanosekundy $0..999\,999\,999$).
* **`clock_gettime(clock_id, &tp)`:** Pobiera aktualny czas z zegara (`0` = sukces, `-1` = błąd):
  * `clock_id` — wybór zegara: `CLOCK_REALTIME` (czas od Epoki Uniksa `1970-01-01 UTC`, może być przestawiony przez system/NTP) lub `CLOCK_MONOTONIC` (czas od startu systemu, **nigdy się nie cofa** — najlepszy do mierzenia upływu czasu).
  * `&tp` — wskaźnik na strukturę `timespec`, do której funkcja zapisze pobrany czas.
* **`clock_getres(clock_id, &res)`:** Zwraca rozdzielczość (najmniejszy krok pomiaru) zegara; dzięki *High-Resolution Timers* (HRT) w Linuksie wynosi zwykle 1 ns (zamiast dawnych *jiffies* zależnych od `HZ`):
  * `clock_id` — identyfikator sprawdzanego zegara.
  * `&res` — wskaźnik na strukturę `timespec`, do której zapisana zostanie rozdzielczość (może być `NULL`, jeśli sprawdzamy tylko, czy `clock_id` istnieje).
* **`nanosleep(&req, &rem)`:** Usypia wątek na zadany czas względny:
  * `&req` — wskaźnik na `struct timespec` określający, jak długo wątek ma spać.
  * `&rem` — wskaźnik na `struct timespec`, gdzie system zapisze pozostały czas spania, jeśli wątek przerwie sygnał (`-1` i `errno = EINTR`; może być `NULL`).

### Jak blokować wiele mutexów, żeby nie było deadlocka

* **Zawsze ta sama globalna kolejność (hierarchia zasobów):** Jeśli wątek potrzebuje zablokować kilka mutexów naraz, **wszystkie wątki** muszą zajmować je w identycznej, z góry ustalonej kolejności — np. zawsze od **najmniejszego indeksu w tablicy** (`i1 < i2`) albo po adresie w pamięci (`&m1 < &m2`).
* **Odblokowywanie:** W praktyce zaleca się odblokowywać w kolejności odwrotnej do blokowania (choć dla samego uniknięcia deadlocka kluczowa jest kolejność `lock`).
* **Minimalny czas blokady:** Trzymaj mutex zajęty najkrócej, jak to możliwe — nigdy nie rób wewnątrz `sleep` ani długich operacji I/O.

# Wysyłanie sygnałów z konsoli

```bash
kill -USR1 $(pgrep main)
kill -USR2 $(pgrep main)
kill -INT $(pgrep main)

for i in {1..10}; do kill -USR1 $(pgrep main); done
for i in {1..10}; do kill -USR1 $(pgrep main); kill -USR2 $(pgrep main); done
```
