// udpserver.cpp
// Компиляция: g++ -std=c++11 udpserver.cpp -o udpserver
// Запуск: ./udpserver PORT_START PORT_END

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <map>
#include <set>
#include <deque>
#include <vector>
#include <fstream>
#include <iostream>
#include <ctime>

using namespace std;

struct ClientInfo {
    set<uint32_t> seen;       // номера сообщений от этого клиента
    deque<uint32_t> last20;   // последние до 20
    time_t last_seen = 0;
};

static map<string, ClientInfo> clients;   // ключ = "ip:port"
static ofstream fout;

static string make_client_id(const sockaddr_in& cli) {
    char ip[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, (void*)&cli.sin_addr, ip, sizeof(ip));
    char buf[64];
    snprintf(buf, sizeof(buf), "%s:%u", ip, ntohs(cli.sin_port));
    return string(buf);
}

static void push_last20(ClientInfo& c, uint32_t idx) {
    for (deque<uint32_t>::iterator it = c.last20.begin(); it != c.last20.end(); ++it) {
        if (*it == idx) { c.last20.erase(it); break; }
    }
    c.last20.push_back(idx);
    while (c.last20.size() > 20) c.last20.pop_front();
}

static void send_reply_by_client(int sock, const sockaddr_in& cli, socklen_t clilen, const ClientInfo& c) {
    if (c.last20.empty()) return;
    vector<char> buf;
    buf.reserve(c.last20.size() * 4);
    for (deque<uint32_t>::const_iterator it = c.last20.begin(); it != c.last20.end(); ++it) {
        uint32_t n = htonl(*it);
        buf.insert(buf.end(), (char*)&n, (char*)&n + 4);
    }
    sendto(sock, &buf[0], (int)buf.size(), 0, (const sockaddr*)&cli, clilen);
}

static void write_msg_line(const sockaddr_in& cli,
                           uint32_t yyyymmdd, uint32_t t1_hms, uint32_t t2_hms,
                           const string& msg)
{
    uint32_t yyyy = yyyymmdd / 10000;
    uint32_t mm   = (yyyymmdd / 100) % 100;
    uint32_t dd   = yyyymmdd % 100;

    int h1 = t1_hms / 10000, m1 = (t1_hms / 100) % 100, s1 = t1_hms % 100;
    int h2 = t2_hms / 10000, m2 = (t2_hms / 100) % 100, s2 = t2_hms % 100;

    char ip[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, (void*)&cli.sin_addr, ip, sizeof(ip));

    fout << ip << ":" << ntohs(cli.sin_port) << " ";
    char stamp[64];
    snprintf(stamp, sizeof(stamp), "%02u.%02u.%04u %02d:%02d:%02d %02d:%02d:%02d ",
             dd, mm, (unsigned)yyyy, h1, m1, s1, h2, m2, s2);
    fout << stamp << msg << "\n";
    fout.flush();
}

int main(int argc, char* argv[]) {
    if (argc != 3) {
        cerr << "Usage: udpserver PORT_START PORT_END\n";
        return 1;
    }
    int p1 = atoi(argv[1]), p2 = atoi(argv[2]);
    if (p1 > p2) { int t = p1; p1 = p2; p2 = t; }

    vector<int> socks;
    for (int port = p1; port <= p2; ++port) {
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s < 0) { perror("socket"); return 1; }

        int fl = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, fl | O_NONBLOCK);

        sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(s, (sockaddr*)&addr, sizeof(addr)) < 0) {
            perror("bind");
            return 1;
        }
        socks.push_back(s);
        cout << "Listening on UDP port " << port << "\n";
    }

    fout.open("msg.txt", ios::app);
    if (!fout.is_open()) {
        cerr << "Cannot open msg.txt\n";
        return 1;
    }

    bool running = true;
    const size_t MAX_DGRAM = 65535;
    vector<char> buf(MAX_DGRAM);

    while (running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        int maxfd = -1;
        for (size_t i = 0; i < socks.size(); ++i) {
            FD_SET(socks[i], &rfds);
            if (socks[i] > maxfd) maxfd = socks[i];
        }

        timeval tv;
        tv.tv_sec = 1; tv.tv_usec = 0;
        int r = select(maxfd + 1, &rfds, NULL, NULL, &tv);
        if (r < 0) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        }

        if (r > 0) {
            for (size_t si = 0; si < socks.size(); ++si) {
                int s = socks[si];
                if (!FD_ISSET(s, &rfds)) continue;

                sockaddr_in cli;
                socklen_t clilen = sizeof(cli);
                ssize_t n = recvfrom(s, &buf[0], (int)buf.size(), 0, (sockaddr*)&cli, &clilen);
                if (n <= 0) continue;

                string cid = make_client_id(cli);
                ClientInfo& C = clients[cid];
                C.last_seen = time(NULL);

                if (n < 20) {
                    send_reply_by_client(s, cli, clilen, C);
                    continue;
                }

                uint32_t idx_n, date_n, t1_n, t2_n, len_n;
                memcpy(&idx_n,  &buf[0] + 0,  4);
                memcpy(&date_n, &buf[0] + 4,  4);
                memcpy(&t1_n,   &buf[0] + 8,  4);
                memcpy(&t2_n,   &buf[0] + 12, 4);
                memcpy(&len_n,  &buf[0] + 16, 4);

                uint32_t idx  = ntohl(idx_n);
                uint32_t date = ntohl(date_n);
                uint32_t t1   = ntohl(t1_n);
                uint32_t t2   = ntohl(t2_n);
                uint32_t len  = ntohl(len_n);

                if (20u + len > (uint32_t)n) {
                    send_reply_by_client(s, cli, clilen, C);
                    continue;
                }

                string text(&buf[0] + 20, &buf[0] + 20 + len);

                bool first_for_client = C.seen.insert(idx).second;
                if (first_for_client) {
                    push_last20(C, idx);
                    write_msg_line(cli, date, t1, t2, text);
                }

                send_reply_by_client(s, cli, clilen, C);

                if (text == "stop") {
                    running = false;
                }
            }
        }

        time_t now = time(NULL);
        for (map<string, ClientInfo>::iterator it = clients.begin(); it != clients.end(); ) {
            if (now - it->second.last_seen > 30) {
                map<string, ClientInfo>::iterator dead = it++;
                clients.erase(dead);
            } else {
                ++it;
            }
        }
    }

    for (size_t i = 0; i < socks.size(); ++i) close(socks[i]);
    fout.close();
    return 0;
}
