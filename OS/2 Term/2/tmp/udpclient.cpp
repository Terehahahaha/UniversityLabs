// udpclient.cpp
// Visual Studio 2010 совместимый (C++03)
// Запуск: udpclient 192.168.50.7:8700 file.txt

#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")

#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <set>
#include <string>
#include <cstring>
#include <cstdlib>

using namespace std;

struct Message {
    unsigned int idx;   // глобальный номер
    unsigned int date_n;
    unsigned int t1_n;
    unsigned int t2_n;
    string text;
};

static bool parse_line(const string& line, int global_index, Message& msg) {
    if (line.empty()) return false;
    string d, t1, t2, rest;
    stringstream ss(line);
    if (!(ss >> d >> t1 >> t2)) return false;
    getline(ss, rest);
    if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);

    int dd, mm, yy, h, m, s, h2, m2, s2;
    if (sscanf(d.c_str(), "%d.%d.%d", &dd, &mm, &yy) != 3) return false;
    if (sscanf(t1.c_str(), "%d:%d:%d", &h, &m, &s) != 3) return false;
    if (sscanf(t2.c_str(), "%d:%d:%d", &h2, &m2, &s2) != 3) return false;

    msg.idx = (unsigned int)global_index; // сквозной индекс
    unsigned int date = (unsigned int)(yy * 10000 + mm * 100 + dd);
    unsigned int tm1 = (unsigned int)(h * 10000 + m * 100 + s);
    unsigned int tm2 = (unsigned int)(h2 * 10000 + m2 * 100 + s2);
    msg.date_n = htonl(date);
    msg.t1_n = htonl(tm1);
    msg.t2_n = htonl(tm2);
    msg.text = rest;
    return true;
}

static void pack_and_send(SOCKET s, const sockaddr_in& serv, const Message& msg) {
    unsigned int idx_n = htonl(msg.idx);
    unsigned int len_n = htonl((unsigned int)msg.text.size());

    vector<char> buf;
    buf.reserve(20 + msg.text.size());
    buf.insert(buf.end(), (char*)&idx_n, (char*)&idx_n + 4);
    buf.insert(buf.end(), (char*)&msg.date_n, (char*)&msg.date_n + 4);
    buf.insert(buf.end(), (char*)&msg.t1_n, (char*)&msg.t1_n + 4);
    buf.insert(buf.end(), (char*)&msg.t2_n, (char*)&msg.t2_n + 4);
    buf.insert(buf.end(), (char*)&len_n, (char*)&len_n + 4);
    buf.insert(buf.end(), msg.text.begin(), msg.text.end());

    sendto(s, &buf[0], (int)buf.size(), 0, (const sockaddr*)&serv, sizeof(serv));
}

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Usage: udpclient IP:PORT file.txt\n";
        return 1;
    }

    string hostport = argv[1];
    string file = argv[2];
    size_t pos = hostport.find(':');
    if (pos == string::npos) {
        std::cerr << "Bad address\n";
        return 1;
    }
    string ip = hostport.substr(0, pos);
    int port = atoi(hostport.substr(pos + 1).c_str());

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "WSAStartup failed\n";
        return 1;
    }

    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == INVALID_SOCKET) {
        std::cerr << "socket() failed\n";
        return 1;
    }

    sockaddr_in serv;
    memset(&serv, 0, sizeof(serv));
    serv.sin_family = AF_INET;
    serv.sin_port = htons(port);

#if (_MSC_VER >= 1800) // VS2013+ (у тебя локально)
    if (InetPtonA(AF_INET, ip.c_str(), &serv.sin_addr) != 1) {
        std::cerr << "Bad IP address\n";
        return 1;
    }
#else                  // VS2010 (на сайте)
    serv.sin_addr.s_addr = inet_addr(ip.c_str());
    if (serv.sin_addr.s_addr == INADDR_NONE) {
        std::cerr << "Bad IP address\n";
        return 1;
    }
#endif

    ifstream fin(file.c_str());
    if (!fin) {
        std::cerr << "Cannot open " << file << "\n";
        return 1;
    }

    vector<Message> msgs;
    string line;
    static int globalIndexCounter = 1; // глобальный счётчик
    while (getline(fin, line)) {
        Message m;
        if (parse_line(line, globalIndexCounter, m)) {
            msgs.push_back(m);
            ++globalIndexCounter;
        }
    }
    if (msgs.empty()) {
        std::cout << "No valid lines\n";
        closesocket(s);
        WSACleanup();
        return 0;
    }

    set<unsigned int> delivered;
    fd_set rfds;
    timeval tv;

    for (;;) {
        for (int i = 0; i < (int)msgs.size(); ++i) {
            if (delivered.count(msgs[i].idx)) continue;
            pack_and_send(s, serv, msgs[i]);
        }

        FD_ZERO(&rfds);
        FD_SET(s, &rfds);
        tv.tv_sec = 0;
        tv.tv_usec = 100000;
        int r = select(0, &rfds, NULL, NULL, &tv);
        if (r > 0) {
            char buf[512]; // ответа до 80 байт (20*4)
            sockaddr_in from;
            int fromlen = sizeof(from);
            int n = recvfrom(s, buf, sizeof(buf), 0, (sockaddr*)&from, &fromlen);
            if (n > 0) {
                for (int i = 0; i + 3 < n; i += 4) {
                    unsigned int x;
                    memcpy(&x, buf + i, 4);
                    delivered.insert(ntohl(x));
                }
            }
        }

        if ((int)delivered.size() >= 20 || (int)delivered.size() == (int)msgs.size())
            break;
    }

    std::cout << "Delivered: " << delivered.size() << "\n";

    closesocket(s);
    WSACleanup();
    return 0;
}
