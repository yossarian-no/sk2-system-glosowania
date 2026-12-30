Vasil Kusmartsev, nr indeksu: 156202

<div align="center">

# Sprawozdanie SK2

## System głosowania

</div>

---

## 1. Opis projektu

### Krótki opis

Celem projektu jest system głosowania w architekturze klient-serwer. Użytkownicy mogą
tworzyć ankiety, dołączać do istniejących ankiet i oddawać w nich głosy. Serwer
przechowuje ankiety oraz ich wyniki, obsługuje wiele ankiet jednocześnie, rozsyła
aktualizacje wyników w czasie rzeczywistym do wszystkich klientów, którzy dołączyli do
danej ankiety, oraz blokuje wielokrotne głosowanie.

Funkcjonalność:

- tworzenie ankiety (pytanie i co najmniej 2 odpowiedzi)
- wyświetlanie listy dostępnych ankiet
- dołączanie do ankiety
- oddawanie głosu
- aktualizacja wyników w czasie rzeczywistym
- blokada wielokrotnego głosowania — użytkownik loguje się nazwą (loginem), a serwer
  pamięta, które loginy już głosowały w danej ankiecie

### Użyta technologia

| Element | Technologia |
|---|---|
| Serwer | C++17, GNU/Linux, API BSD sockets |
| Współbieżność serwera | jeden wątek, multipleksowanie gniazd funkcją `poll()` |
| Protokół transportowy | TCP |
| Klient | Python 3, interfejs graficzny w bibliotece tkinter |
| Przechowywanie danych | w pamięci serwera (kontenery STL), bez zapisu na dysk |
| Budowanie | Makefile (`g++`) |

---

## 2. Opis komunikacji pomiędzy serwerem i klientem

Klient łączy się z serwerem przez TCP (domyślnie port 1100). Komunikaty są tekstowe
(UTF-8), każdy zajmuje jedną linię zakończoną znakiem `\n`. Pola w linii rozdziela znak
`|`, dlatego klient zamienia go w tekstach użytkownika na `/`.

### Komunikaty klient → serwer

| Komunikat | Opis |
|---|---|
| `LOGIN\|login` | logowanie, wymagane przed innymi komendami |
| `LIST` | pobranie listy ankiet |
| `CREATE\|pytanie\|odp1\|odp2\|...` | utworzenie ankiety |
| `JOIN\|id` | dołączenie do ankiety |
| `VOTE\|id\|nr` | oddanie głosu, odpowiedzi są numerowane od 1 |

### Komunikaty serwer → klient

| Komunikat | Opis |
|---|---|
| `OK\|LOGIN`, `OK\|CREATE\|id`, `OK\|VOTE` | potwierdzenie operacji |
| `ERROR\|opis` | błąd, np. ponowny głos lub brak ankiety |
| `POLLS\|id\|pytanie\|...` | lista ankiet: odpowiedź na `LIST`, a po utworzeniu ankiety wysyłana do wszystkich zalogowanych |
| `RESULTS\|id\|pytanie\|odp1\|głosy1\|...` | wyniki: odpowiedź na `JOIN`, a po każdym głosie wysyłane do wszystkich uczestników ankiety |

### Schemat

Obaj klienci są już zalogowani (`LOGIN`).

```text
 Klient A                        Serwer                           Klient B
│                                  │                                  │
│────── CREATE|Kawa?|Tak|Nie ─────>│                                  │
│<────────── OK|CREATE|1 ──────────│                                  │
│<───────── POLLS|1|Kawa? ─────────│───────── POLLS|1|Kawa? ─────────>│
│───────────── JOIN|1 ────────────>│                                  │
│<── RESULTS|1|Kawa?|Tak|0|Nie|0 ──│                                  │
│                                  │<───────────── JOIN|1 ────────────│
│                                  │── RESULTS|1|Kawa?|Tak|0|Nie|0 ──>│
│                                  │<──────────── VOTE|1|2 ───────────│
│                                  │──────────── OK|VOTE ────────────>│
│<── RESULTS|1|Kawa?|Tak|0|Nie|1 ──│── RESULTS|1|Kawa?|Tak|0|Nie|1 ──>│
│                                  │<──────────── VOTE|1|1 ───────────│
│                                  │──── ERROR|Już głosowałeś... ────>│
│                                  │                                  │
```

---

## 3. Podsumowanie

### Najważniejsze informacje o implementacji

- **Struktura serwera:** cały serwer jest w pliku `server.cpp`. Główna pętla w `main()`
  czeka na zdarzenia, `readFrom()` odbiera dane, a `handleLine()` rozpoznaje komendę
  i wywołuje odpowiednią funkcję (`handleLogin()`, `handleCreate()`, `handleJoin()`,
  `handleVote()`).
- **Współbieżność:** jeden wątek i jedna pętla `poll()` obsługują gniazdo nasłuchujące oraz
  wszystkie połączenia klientów. Dzięki temu dostęp do danych nie wymaga synchronizacji.
- **Przechowywanie ankiet:** `std::map<int, Poll>`, gdzie kluczem jest id ankiety. Dane są
  tylko w pamięci, więc znikają po wyłączeniu serwera.
- **Blokada wielokrotnego głosowania:** każda ankieta ma zbiór loginów, które już głosowały.
  Ponowne połączenie z tym samym loginem nie pozwala zagłosować drugi raz. Dwóch klientów
  nie może jednocześnie używać tego samego loginu. Nie ma haseł, więc użytkownik może
  zalogować się pod inną nazwą i zagłosować ponownie.
- **Aktualizacja w czasie rzeczywistym:** każda ankieta ma zbiór gniazd uczestników. Po
  oddaniu głosu serwer sam wysyła im nowe wyniki, klient nie musi o nie pytać.
- **Rozłączenie klienta:** gdy `recv()` zwróci 0 lub błąd, serwer zamyka gniazdo i usuwa
  klienta z ankiet. Oddane głosy zostają.
- **Klient:** program okienkowy w pliku `client.py`. Co 100 ms sprawdza funkcją `select()`,
  czy przyszły dane, dlatego okno się nie zawiesza i nie są potrzebne wątki.

### Uruchomienie

```bash
# serwer (GNU/Linux)
sudo apt install g++ make
make
./server 1100

# klient (Python 3 z tkinter, w Ubuntu: sudo apt install python3-tk)
python3 client.py
```

### Co sprawiło trudność

- **Podział danych na komunikaty.** TCP przesyła strumień bajtów, więc jeden `recv()` może
  zwrócić pół komunikatu albo kilka naraz. Każdy klient ma bufor wejściowy, z którego
  serwer wyjmuje tylko pełne linie.
- **Wysyłanie bez blokowania.** W serwerze jednowątkowym jeden wolny klient mógłby zatrzymać
  wszystkich. Dane trafiają najpierw do bufora klienta, a `send()` jest wywoływane
  z flagą `MSG_DONTWAIT` dopiero, gdy `poll()` zgłosi gotowość gniazda (`POLLOUT`).
- **Zerwane połączenia.** Zapis do zamkniętego gniazda domyślnie kończy cały program
  sygnałem `SIGPIPE`. Rozwiązaniem jest flaga `MSG_NOSIGNAL`.
