// udpclient.cpp
// ОС: Windows
// g++ (MinGW) или MSVC
// Запуск: udpclient IP:PORT file.txt
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <set>
#include <map>
#include <string>
#include <chrono>

#pragma comment(lib, "ws2_32.lib")

using namespace std;

struct Message {
    uint32_t idx;
    uint32_t date;
    uint32_t t1;
    uint32_t t2;
    string text;
};

// ================= Парсер строки ==================
bool parse_line(const string& line, int index, Message& msg) {
    if (line.empty()) return false;
    stringstream ss(line);
    string d, t1, t2;
    if (!(ss >> d >> t1 >> t2)) return false;
    string rest;
    getline(ss, rest);
    if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);

    int dd, mm, yy;
    if (sscanf(d.c_str(), "%d.%d.%d", &dd, &mm, &yy) != 3) return false;
    int h, m, s;
    if (sscanf(t1.c_str(), "%d:%d:%d", &h, &m, &s) != 3) return false;
    int h2, m2, s2;
    if (sscanf(t2.c_str(), "%d:%d:%d", &h2, &m2, &s2) != 3) return false;

    msg.idx = index;
    msg.date = htonl(yy * 10000 + mm * 100 + dd);
    msg.t1 = htonl(h * 10000 + m * 100 + s);
    msg.t2 = htonl(h2 * 10000 + m2 * 100 + s2);
    msg.text = rest;
    return true;
}

// ================= Формирование пакета ==============
vector<char> make_packet(const Message& m) {
    vector<char> buf;
    uint32_t idx = htonl(m.idx);
    uint32_t len = htonl((uint32_t)m.text.size());

    buf.insert(buf.end(), (char*)&idx, (char*)&idx + 4);
    buf.insert(buf.end(), (char*)&m.date, (char*)&m.date + 4);
    buf.insert(buf.end(), (char*)&m.t1, (char*)&m.t1 + 4);
    buf.insert(buf.end(), (char*)&m.t2, (char*)&m.t2 + 4);
    buf.insert(buf.end(), (char*)&len, (char*)&len + 4);
    buf.insert(buf.end(), m.text.begin(), m.text.end());
    return buf;
}

int main(int argc, char* argv[]) {
    if (argc != 3) {
        cerr << "Usage: udpclient IP:PORT file.txt\n";
        return 1;
    }

    string addr_str = argv[1];
    string file = argv[2];
    string ip = addr_str.substr(0, addr_str.find(':'));
    int port = stoi(addr_str.substr(addr_str.find(':') + 1));

    // Init Winsock
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        cerr << "WSAStartup failed\n";
        return 1;
    }

    SOCKET sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock == INVALID_SOCKET) {
        cerr << "socket() failed\n";
        return 1;
    }

    sockaddr_in serv{};
    serv.sin_family = AF_INET;
    serv.sin_port = htons(port);
    inet_pton(AF_INET, ip.c_str(), &serv.sin_addr);

    // Читаем входной файл
    ifstream fin(file);
    if (!fin.is_open()) {
        cerr << "Cannot open file: " << file << endl;
        return 1;
    }

    vector<Message> msgs;
    string line;
    int idx = 0;
    while (getline(fin, line)) {
        Message m;
        if (parse_line(line, idx, m)) {
            msgs.push_back(m);
            idx++;
        }
    }

    set<int> delivered;
    fd_set fds;
    timeval tv;
    bool stop = false;

    while (!stop) {
        // отправляем недостающие
        for (auto& m : msgs) {
            if (delivered.count(m.idx)) continue;
            auto buf = make_packet(m);
            sendto(sock, buf.data(), (int)buf.size(), 0, (sockaddr*)&serv, sizeof(serv));
        }

        // ждем ответа 100 мс
        FD_ZERO(&fds);
        FD_SET(sock, &fds);
        tv.tv_sec = 0; tv.tv_usec = 100000;
        int r = select(0, &fds, NULL, NULL, &tv);

        if (r > 0) {
            char buf[1024];
            sockaddr_in from;
            int fromlen = sizeof(from);
            int n = recvfrom(sock, buf, sizeof(buf), 0, (sockaddr*)&from, &fromlen);
            if (n > 0) {
                for (int i = 0; i + 3 < n; i += 4) {
                    uint32_t idx;
                    memcpy(&idx, buf + i, 4);
                    delivered.insert(ntohl(idx));
                }
            }
        }

        if (delivered.size() >= 20 || delivered.size() == msgs.size()) {
            stop = true;
        }
    }

    closesocket(sock);
    WSACleanup();
    cout << "All done, delivered: " << delivered.size() << endl;
    return 0;
}
