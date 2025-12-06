// tcpclient.cpp
// Linux (g++), protocol: send "put" then binary messages as specified.
// Build: g++ -std=c++11 -O2 -Wall tcpclient.cpp -o tcpclient

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using uint = unsigned int;
using uchar = unsigned char;

struct MsgLine {
    uint32_t idx;
    uint32_t date_val;
    uint32_t time1_val;
    uint32_t time2_val;
    std::string msg;
};

bool parse_line(const std::string& line, MsgLine& out, uint32_t idx) {
    if (line.empty()) return false;
    std::istringstream iss(line);
    std::string date, t1, t2;
    if (!(iss >> date >> t1 >> t2)) return false;

    int dd, mm, yyyy;
    if (sscanf(date.c_str(), "%d.%d.%d", &dd, &mm, &yyyy) != 3) return false;
    int h1, m1, s1, h2, m2, s2;
    if (sscanf(t1.c_str(), "%d:%d:%d", &h1, &m1, &s1) != 3) return false;
    if (sscanf(t2.c_str(), "%d:%d:%d", &h2, &m2, &s2) != 3) return false;

    std::string rest;
    std::getline(iss, rest);
    if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);

    out.idx = htonl(idx);
    uint datev = (uint)yyyy * 10000u + (uint)mm * 100u + (uint)dd;
    uint t1v = (uint)h1 * 10000u + (uint)m1 * 100u + (uint)s1;
    uint t2v = (uint)h2 * 10000u + (uint)m2 * 100u + (uint)s2;
    out.date_val = htonl(datev);
    out.time1_val = htonl(t1v);
    out.time2_val = htonl(t2v);
    out.msg = rest;
    return true;
}

int connect_with_retries(const char* host, const char* port) {
    struct addrinfo hints, *res = nullptr, *p;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    int rc = getaddrinfo(host, port, &hints, &res);
    if (rc != 0) {
        std::cerr << "getaddrinfo: " << gai_strerror(rc) << "\n";
        return -1;
    }

    int sock = -1;
    for (int tries = 0; tries < 10; tries++) {
        for (p = res; p; p = p->ai_next) {
            sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
            if (sock < 0) continue;
            if (connect(sock, p->ai_addr, p->ai_addrlen) == 0) {
                freeaddrinfo(res);
                return sock;
            }
            close(sock);
            sock = -1;
        }
        usleep(100 * 1000); // 100 ms
    }
    freeaddrinfo(res);
    return -1;
}

ssize_t send_all(int s, const void* buf, size_t len) {
    size_t sent = 0;
    const char* p = (const char*)buf;
    while (sent < len) {
        ssize_t r = send(s, p + sent, len - sent, MSG_NOSIGNAL);
        if (r <= 0) return -1;
        sent += r;
    }
    return (ssize_t)sent;
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: tcpclient IP:PORT file.txt\n";
        return 1;
    }
    std::string addrport = argv[1];
    std::string infile = argv[2];

    size_t colon = addrport.find(':');
    if (colon == std::string::npos) {
        std::cerr << "Address must be IP:PORT\n";
        return 1;
    }
    std::string ip = addrport.substr(0, colon);
    std::string port = addrport.substr(colon + 1);

    std::ifstream fin(infile.c_str());
    if (!fin) {
        std::cerr << "Cannot open input file\n";
        return 1;
    }

    std::vector<MsgLine> msgs;
    std::string line;
    uint32_t idx = 0;
    while (std::getline(fin, line)) {
        if (line.empty()) continue;
        MsgLine ml;
        if (parse_line(line, ml, idx)) {
            msgs.push_back(ml);
            idx++;
        }
    }

    int sock = connect_with_retries(ip.c_str(), port.c_str());
    if (sock < 0) {
        std::cerr << "Failed to connect after 10 attempts\n";
        return 1;
    }

    const char header[] = { 'p','u','t' };
    if (send_all(sock, header, 3) < 0) {
        perror("send");
        close(sock);
        return 1;
    }

    size_t expected_ok = msgs.size();
    size_t got_ok = 0;
    char tmp[512];


    auto try_recv_ok = [&]() {
        int r;
        while ((r = recv(sock, tmp, sizeof(tmp), MSG_DONTWAIT)) > 0) {
            for (int i = 0; i + 1 < r; i++) {
                if (tmp[i] == 'o' && tmp[i + 1] == 'k') {
                    got_ok++;
                    i++;
                }
            }
        }
    };

    // отправка сообщений с параллельным приёмом ok
    for (size_t i = 0; i < msgs.size(); ++i) {
        const MsgLine& m = msgs[i];
        uint32_t msglen = htonl((uint32_t)m.msg.size());
        if (send_all(sock, &m.idx, 4) < 0) break;
        if (send_all(sock, &m.date_val, 4) < 0) break;
        if (send_all(sock, &m.time1_val, 4) < 0) break;
        if (send_all(sock, &m.time2_val, 4) < 0) break;
        if (send_all(sock, &msglen, 4) < 0) break;
        if (!m.msg.empty())
            if (send_all(sock, m.msg.data(), m.msg.size()) < 0) break;

        try_recv_ok(); // читаем ok сразу
    }

    // дочитываем все оставшиеся подтверждения
    while (got_ok < expected_ok) {
        int r = recv(sock, tmp, sizeof(tmp), 0);
        if (r < 0) {
            perror("recv");
            close(sock);
            return 1;
        } else if (r == 0) {
            // сервер закрыл соединение
            if (got_ok >= expected_ok) {
                close(sock);
                return 0; // всё успешно
            }
            std::cerr << "Connection closed by server before final OK\n";
            close(sock);
            return 1;
        }
        for (int i = 0; i + 1 < r; i++) {
            if (tmp[i] == 'o' && tmp[i + 1] == 'k') {
                got_ok++;
                i++;
            }
        }
    }

    close(sock);
    return 0;
}