# LAB3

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
