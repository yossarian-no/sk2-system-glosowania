// System głosowania - serwer (TCP, BSD sockets, jeden wątek + poll)
// Uruchomienie: ./server [port]

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

struct Client {
    std::string login;  // pusty = klient jeszcze się nie zalogował
    std::string in;     // odebrane dane, które nie tworzą jeszcze całej linii
    std::string out;    // dane czekające na wysłanie
};

struct Poll {
    std::string question;
    std::vector<std::string> answers;
    std::vector<int> votes;       // votes[i] = liczba głosów na answers[i]
    std::set<std::string> voted;  // loginy, które już głosowały
    std::set<int> members;        // gniazda klientów, którzy dołączyli
};

const size_t MAX_LINE = 4096;

std::map<int, Client> clients;  // klucz: deskryptor gniazda
std::map<int, Poll> polls;      // klucz: id ankiety
int nextPollId = 1;

// Dzieli linię "A|B|C" na pola {"A", "B", "C"}
std::vector<std::string> split(const std::string &line) {
    std::vector<std::string> fields;
    size_t start = 0, end;
    while ((end = line.find('|', start)) != std::string::npos) {
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    fields.push_back(line.substr(start));
    return fields;
}

// Dopisuje komunikat do bufora klienta. Właściwe wysłanie robi flushOut().
void sendLine(int fd, const std::string &line) {
    clients[fd].out += line + "\n";
}

std::string pollsLine() {
    std::string line = "POLLS";
    for (auto &[id, poll] : polls)
        line += "|" + std::to_string(id) + "|" + poll.question;
    return line;
}

std::string resultsLine(int id) {
    Poll &poll = polls[id];
    std::string line = "RESULTS|" + std::to_string(id) + "|" + poll.question;
    for (size_t i = 0; i < poll.answers.size(); i++)
        line += "|" + poll.answers[i] + "|" + std::to_string(poll.votes[i]);
    return line;
}

void handleLogin(int fd, const std::vector<std::string> &f) {
    if (f.size() != 2 || f[1].empty())
        return sendLine(fd, "ERROR|Podaj login");
    if (!clients[fd].login.empty())
        return sendLine(fd, "ERROR|Jesteś już zalogowany");
    for (auto &[otherFd, client] : clients)
        if (client.login == f[1])
            return sendLine(fd, "ERROR|Ten login jest zajęty");

    clients[fd].login = f[1];
    sendLine(fd, "OK|LOGIN");
}

void handleCreate(int fd, const std::vector<std::string> &f) {
    if (f.size() < 4)
        return sendLine(fd, "ERROR|Podaj pytanie i co najmniej 2 odpowiedzi");
    for (auto &field : f)
        if (field.empty())
            return sendLine(fd, "ERROR|Pytanie i odpowiedzi nie mogą być puste");

    Poll poll;
    poll.question = f[1];
    poll.answers.assign(f.begin() + 2, f.end());
    poll.votes.assign(poll.answers.size(), 0);

    int id = nextPollId++;
    polls[id] = poll;
    sendLine(fd, "OK|CREATE|" + std::to_string(id));

    // nowa lista ankiet dla wszystkich zalogowanych
    for (auto &[otherFd, client] : clients)
        if (!client.login.empty())
            sendLine(otherFd, pollsLine());
}

void handleJoin(int fd, const std::vector<std::string> &f) {
    int id = f.size() == 2 ? atoi(f[1].c_str()) : 0;
    if (!polls.count(id))
        return sendLine(fd, "ERROR|Nie ma takiej ankiety");

    polls[id].members.insert(fd);
    sendLine(fd, resultsLine(id));
}

void handleVote(int fd, const std::vector<std::string> &f) {
    int id = f.size() == 3 ? atoi(f[1].c_str()) : 0;
    if (!polls.count(id))
        return sendLine(fd, "ERROR|Nie ma takiej ankiety");

    Poll &poll = polls[id];
    int answer = atoi(f[2].c_str());  // odpowiedzi są numerowane od 1
    if (!poll.members.count(fd))
        return sendLine(fd, "ERROR|Najpierw dołącz do ankiety");
    if (answer < 1 || answer > (int)poll.answers.size())
        return sendLine(fd, "ERROR|Nie ma takiej odpowiedzi");
    if (poll.voted.count(clients[fd].login))
        return sendLine(fd, "ERROR|Już głosowałeś w tej ankiecie");

    poll.votes[answer - 1]++;
    poll.voted.insert(clients[fd].login);
    sendLine(fd, "OK|VOTE");

    // nowe wyniki dla wszystkich uczestników ankiety
    for (int member : poll.members)
        sendLine(member, resultsLine(id));
}

void handleLine(int fd, const std::string &line) {
    std::vector<std::string> f = split(line);

    if (f[0] == "LOGIN")
        handleLogin(fd, f);
    else if (clients[fd].login.empty())
        sendLine(fd, "ERROR|Najpierw się zaloguj");
    else if (f[0] == "LIST")
        sendLine(fd, pollsLine());
    else if (f[0] == "CREATE")
        handleCreate(fd, f);
    else if (f[0] == "JOIN")
        handleJoin(fd, f);
    else if (f[0] == "VOTE")
        handleVote(fd, f);
    else
        sendLine(fd, "ERROR|Nieznana komenda");
}

void removeClient(int fd) {
    std::cout << "Rozłączono klienta " << fd << std::endl;
    for (auto &[id, poll] : polls)
        poll.members.erase(fd);
    clients.erase(fd);
    close(fd);
}

// Odbiera dane i obsługuje wszystkie pełne linie.
// Zwraca false, gdy klienta trzeba rozłączyć.
bool readFrom(int fd) {
    char buf[1024];
    ssize_t n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0)
        return false;

    std::string &in = clients[fd].in;
    in.append(buf, n);

    size_t end;
    while ((end = in.find('\n')) != std::string::npos) {
        std::string line = in.substr(0, end);
        in.erase(0, end + 1);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        handleLine(fd, line);
    }
    return in.size() <= MAX_LINE;
}

// Wysyła tyle z bufora, ile przyjmie gniazdo. Reszta czeka na następny POLLOUT.
bool flushOut(int fd) {
    std::string &out = clients[fd].out;
    ssize_t n = send(fd, out.data(), out.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
    if (n == -1)
        return errno == EAGAIN || errno == EWOULDBLOCK;
    out.erase(0, n);
    return true;
}

int main(int argc, char *argv[]) {
    int port = argc > 1 ? atoi(argv[1]) : 1100;

    int serverFd = socket(AF_INET, SOCK_STREAM, 0);
    if (serverFd == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    // pozwala od razu uruchomić serwer ponownie na tym samym porcie
    int one = 1;
    setsockopt(serverFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(serverFd, (sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("bind");
        return EXIT_FAILURE;
    }
    if (listen(serverFd, 10) == -1) {
        perror("listen");
        return EXIT_FAILURE;
    }
    std::cout << "Serwer działa na porcie " << port << std::endl;

    while (true) {
        // lista gniazd do obserwowania: najpierw nasłuchujące, potem klienci
        std::vector<pollfd> fds;
        fds.push_back({serverFd, POLLIN, 0});
        for (auto &[fd, client] : clients) {
            short events = POLLIN;
            if (!client.out.empty())
                events |= POLLOUT;
            fds.push_back({fd, events, 0});
        }

        if (poll(fds.data(), fds.size(), -1) == -1) {
            perror("poll");
            return EXIT_FAILURE;
        }

        for (size_t i = 1; i < fds.size(); i++) {
            int fd = fds[i].fd;
            bool ok = true;
            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR))
                ok = readFrom(fd);
            if (ok && (fds[i].revents & POLLOUT))
                ok = flushOut(fd);
            if (!ok)
                removeClient(fd);
        }

        // nowy klient
        if (fds[0].revents & POLLIN) {
            int fd = accept(serverFd, nullptr, nullptr);
            if (fd == -1) {
                perror("accept");
            } else {
                clients[fd] = Client{};
                std::cout << "Połączono klienta " << fd << std::endl;
            }
        }
    }
}
