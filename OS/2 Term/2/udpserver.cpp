// udpserver.cpp
// ОС: Linux
// g++ -std=c++11 udpserver.cpp -o udpserver
// Запуск: udpserver PORT_START PORT_END

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <map>
#include <set>
#include <vector>
#include <string>
#include <fstream>
#include <iostream>
#include <ctime>

using namespace std;

struct ClientInfo {
    set<uint32_t> received;
    time_t last_seen;
};

struct Message {
    uint32_t idx;
    string original;
};

map<string, ClientInfo> clients;
map<uint32_t, Message> all_msgs;

void send_reply(int sock, sockaddr_in& cli, socklen_t clilen) {
    vector<char> buf;
    int count = 0;
    for (auto it = all_msgs.rbegin(); it != all_msgs.rend() && count < 20; ++it, ++count) {
        uint32_t id = htonl(it->first);
        buf.insert(buf.end(), (char*)&id, (char*)&id + 4);
    }
    if (!buf.empty())
        sendto(sock, buf.data(), buf.size(), 0, (sockaddr*)&cli, clilen);
}

int main(int argc, char* argv[]) {
    if (argc != 3) {
        cerr << "Usage: udpserver PORT_START PORT_END\n";
        return 1;
    }

    int p1 = atoi(argv[1]);
    int p2 = atoi(argv[2]);
    if (p1 > p2) swap(p1, p2);

    vector<int> socks;
    for (int port = p1; port <= p2; port++) {
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s < 0) { perror("socket"); return 1; }

        fcntl(s, F_SETFL, O_NONBLOCK);

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        addr.sin_addr.s_addr = htonl(INADDR_ANY);

        if (bind(s, (sockaddr*)&addr, sizeof(addr)) < 0) {
            perror("bind"); return 1;
        }
        socks.push_back(s);
        cout << "Listening on UDP port " << port << endl;
    }

    ofstream fout("msg.txt", ios::app);

    bool running = true;
    while (running) {
        fd_set fds;
        FD_ZERO(&fds);
        int maxfd = -1;
        for (int s : socks) {
            FD_SET(s, &fds);
            if (s > maxfd) maxfd = s;
        }

        timeval tv{1, 0};
        int r = select(maxfd + 1, &fds, NULL, NULL, &tv);
        if (r > 0) {
            for (int s : socks) {
                if (!FD_ISSET(s, &fds)) continue;
                char buf[2048];
                sockaddr_in cli;
                socklen_t clilen = sizeof(cli);
                int n = recvfrom(s, buf, sizeof(buf), 0, (sockaddr*)&cli, &clilen);
                if (n <= 0) continue;

                string id = string(inet_ntoa(cli.sin_addr)) + ":" + to_string(ntohs(cli.sin_port));
                clients[id].last_seen = time(NULL);

                if (n < 20) continue; // минимум 5 полей
                uint32_t idx;
                memcpy(&idx, buf, 4);
                idx = ntohl(idx);

                if (all_msgs.count(idx)) {
                    send_reply(s, cli, clilen);
                    continue;
                }

                uint32_t len;
                memcpy(&len, buf + 16, 4);
                len = ntohl(len);

                string text(buf + 20, buf + 20 + len);

                // вывод в файл
                fout << id << " " << text << endl;
                fout.flush();

                all_msgs[idx] = {idx, text};

                if (text == "stop") {
                    send_reply(s, cli, clilen);
                    running = true; // завершаем после ответа
                } else {
                    send_reply(s, cli, clilen);
                }
            }
        }

        // чистка неактивных клиентов
        time_t now = time(NULL);
        for (auto it = clients.begin(); it != clients.end();) {
            if (now - it->second.last_seen > 30) it = clients.erase(it);
            else ++it;
        }
    }

    for (int s : socks) close(s);
    fout.close();
    return 0;
}