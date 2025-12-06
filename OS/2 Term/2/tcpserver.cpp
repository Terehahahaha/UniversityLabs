// tcpserver.cpp
// Windows, MSVC 2010 (VS2010)
// Build: cl tcpserver.cpp /EHsc /Fe:tcpserver.exe ws2_32.lib
#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <map>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <iomanip>

#pragma comment(lib, "ws2_32.lib")

struct Client {
    SOCKET s;
    std::string inbuf;
    char cmd[4];
    enum State { CMD, RECV_MSG } state;

    int recv_step;          // 0: header, 1: body
    char header[20];
    uint32_t idx_net, date_net, t1_net, t2_net;
    uint32_t expected_len;
    std::string msgbuf;

    sockaddr_in addr;

    Client() {
        s = INVALID_SOCKET;
        state = CMD;
        recv_step = 0;
        expected_len = 0;
        idx_net = date_net = t1_net = t2_net = 0;
        memset(cmd, 0, sizeof(cmd));
        memset(header, 0, sizeof(header));
        memset(&addr, 0, sizeof(addr));
    }
};

static std::map<WSAEVENT, Client> clients;
static SOCKET listen_sock = INVALID_SOCKET;
static WSAEVENT listen_event = NULL;
static const char OK2[] = { 'o','k' };

static std::string ipport_of(const sockaddr_in& a) {
    char buf[64];
    unsigned int ip = ntohl(a.sin_addr.s_addr);
    sprintf(buf, "%u.%u.%u.%u:%u",
        (ip >> 24) & 0xFF, (ip >> 16) & 0xFF,
        (ip >> 8) & 0xFF, ip & 0xFF,
        ntohs(a.sin_port));
    return std::string(buf);
}

static void write_msg_txt(const std::string& ipport, const std::string& line) {
    std::ofstream f("msg.txt", std::ios::app);
    if (f) f << ipport << " " << line << "\n";
}

static void close_all_and_exit() {
    for (std::map<WSAEVENT, Client>::iterator it = clients.begin(); it != clients.end(); ++it) {
        if (it->second.s != INVALID_SOCKET) closesocket(it->second.s);
        if (it->first) WSACloseEvent(it->first);
    }
    clients.clear();
    if (listen_sock != INVALID_SOCKET) closesocket(listen_sock);
    if (listen_event) WSACloseEvent(listen_event);
    WSACleanup();
    exit(0);
}

// отправка всех байт буфера с учЄтом WSAEWOULDBLOCK
static void send_all(SOCKET s, const char* data, int len) {
    int off = 0;
    while (off < len) {
        int w = send(s, data + off, len - off, 0);
        if (w == SOCKET_ERROR) {
            int ee = WSAGetLastError();
            if (ee == WSAEWOULDBLOCK) { Sleep(1); continue; }
            break;
        }
        off += w;
    }
}

// handle "get": читать msg.txt, отправл€ть бинарные записи
static void handle_get_and_close(WSAEVENT ev, std::vector<WSAEVENT>& events) {
    Client& c = clients[ev];
    std::ifstream f("msg.txt");
    if (f) {
        std::string line;
        uint32_t msgnum = 0;
        while (std::getline(f, line)) {
            if (line.empty()) continue;
            size_t sp = line.find(' ');
            if (sp == std::string::npos) continue;
            std::string rest = line.substr(sp + 1);

            std::istringstream iss(rest);
            std::string date, t1, t2;
            if (!(iss >> date >> t1 >> t2)) continue;
            std::string restmsg;
            std::getline(iss, restmsg);
            if (!restmsg.empty() && restmsg[0] == ' ') restmsg.erase(0, 1);

            int dd, mm, yyyy;
            if (sscanf(date.c_str(), "%d.%d.%d", &dd, &mm, &yyyy) != 3) continue;
            uint32_t datev = (uint32_t)yyyy * 10000u + (uint32_t)mm * 100u + (uint32_t)dd;

            int h1, m1, s1, h2, m2, s2;
            if (sscanf(t1.c_str(), "%d:%d:%d", &h1, &m1, &s1) != 3) continue;
            if (sscanf(t2.c_str(), "%d:%d:%d", &h2, &m2, &s2) != 3) continue;
            uint32_t t1v = (uint32_t)h1 * 10000u + (uint32_t)m1 * 100u + (uint32_t)s1;
            uint32_t t2v = (uint32_t)h2 * 10000u + (uint32_t)m2 * 100u + (uint32_t)s2;

            uint32_t net_idx = htonl(msgnum++);
            uint32_t net_date = htonl(datev);
            uint32_t net_t1 = htonl(t1v);
            uint32_t net_t2 = htonl(t2v);
            uint32_t net_len = htonl((uint32_t)restmsg.size());

            send_all(c.s, (char*)&net_idx, 4);
            send_all(c.s, (char*)&net_date, 4);
            send_all(c.s, (char*)&net_t1, 4);
            send_all(c.s, (char*)&net_t2, 4);
            send_all(c.s, (char*)&net_len, 4);
            if (!restmsg.empty()) send_all(c.s, restmsg.data(), (int)restmsg.size());
        }
    }
    // закрыть и убрать клиента из таблиц
    closesocket(c.s);
    WSACloseEvent(ev);
    // удалить из массива events
    for (size_t i = 0; i < events.size(); ++i) {
        if (events[i] == ev) { events.erase(events.begin() + i); break; }
    }
    clients.erase(ev);
}

int main(int argc, char** argv) {
    if (argc != 2) { printf("Usage: tcpserver PORT\n"); return 1; }
    int port = atoi(argv[1]);

    WSADATA wsd;
    if (WSAStartup(MAKEWORD(2, 2), &wsd) != 0) { printf("WSAStartup failed\n"); return 1; }

    listen_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_sock == INVALID_SOCKET) { printf("socket() failed\n"); WSACleanup(); return 1; }

    sockaddr_in addr; addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(listen_sock, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        printf("bind() failed\n"); closesocket(listen_sock); WSACleanup(); return 1;
    }
    if (listen(listen_sock, SOMAXCONN) == SOCKET_ERROR) {
        printf("listen() failed\n"); closesocket(listen_sock); WSACleanup(); return 1;
    }

    listen_event = WSACreateEvent();
    WSAEventSelect(listen_sock, listen_event, FD_ACCEPT);

    std::vector<WSAEVENT> events; events.push_back(listen_event);
    printf("Listening on port %d\n", port);

    while (true) {
        DWORD idx = WSAWaitForMultipleEvents((DWORD)events.size(), &events[0], FALSE, 1000, FALSE);
        if (idx == WSA_WAIT_TIMEOUT) continue;
        if (idx == WSA_WAIT_FAILED) break;

        DWORD base = idx - WSA_WAIT_EVENT_0;
        WSAResetEvent(events[base]);

        if (events[base] == listen_event) {
            sockaddr_in cliaddr; int len = sizeof(cliaddr);
            SOCKET cs = accept(listen_sock, (sockaddr*)&cliaddr, &len);
            if (cs == INVALID_SOCKET) continue;
            u_long mode = 1; ioctlsocket(cs, FIONBIO, &mode);
            WSAEVENT ev = WSACreateEvent();
            WSAEventSelect(cs, ev, FD_READ | FD_CLOSE);
            events.push_back(ev);
            Client c; c.s = cs; c.addr = cliaddr;
            clients[ev] = c;
            printf("New client %s\n", ipport_of(cliaddr).c_str());
        }
        else {
            WSAEVENT ev = events[base];
            std::map<WSAEVENT, Client>::iterator it = clients.find(ev);
            if (it == clients.end()) continue;
            Client& c = it->second;

            WSANETWORKEVENTS ne;
            if (WSAEnumNetworkEvents(c.s, ev, &ne) != 0) continue;

            if (ne.lNetworkEvents & FD_READ) {
                // читать до WSAEWOULDBLOCK
                char buf[4096];
                for (;;) {
                    int r = recv(c.s, buf, sizeof(buf), 0);
                    if (r > 0) { c.inbuf.append(buf, buf + r); }
                    else if (r == SOCKET_ERROR) {
                        int e = WSAGetLastError();
                        if (e == WSAEWOULDBLOCK) break;
                        // ошибка Ч закрыть клиента
                        closesocket(c.s); WSACloseEvent(ev);
                        events.erase(events.begin() + base); clients.erase(ev);
                        goto next_event;
                    }
                    else { // r == 0
                        // клиент закрылс€
                        closesocket(c.s); WSACloseEvent(ev);
                        events.erase(events.begin() + base); clients.erase(ev);
                        goto next_event;
                    }
                }

                // парсинг
                for (;;) {
                    if (c.state == Client::CMD) {
                        if (c.inbuf.size() < 3) break;
                        memcpy(c.cmd, c.inbuf.data(), 3);
                        c.inbuf.erase(0, 3);

                        if (memcmp(c.cmd, "put", 3) == 0) {
                            c.state = Client::RECV_MSG; c.recv_step = 0;
                        }
                        else if (memcmp(c.cmd, "get", 3) == 0) {
                            handle_get_and_close(ev, events);
                            goto next_event; // этот ev уже удалЄн
                        }
                        else {
                            // неизвестна€ команда Ч закрыть
                            closesocket(c.s); WSACloseEvent(ev);
                            events.erase(events.begin() + base); clients.erase(ev);
                            goto next_event;
                        }
                    }
                    else if (c.state == Client::RECV_MSG) {
                        if (c.recv_step == 0) {
                            if (c.inbuf.size() < 20) break;
                            memcpy(c.header, c.inbuf.data(), 20);
                            c.inbuf.erase(0, 20);

                            uint32_t idx_net, date_net, t1_net, t2_net, len_net;
                            memcpy(&idx_net, c.header + 0, 4);
                            memcpy(&date_net, c.header + 4, 4);
                            memcpy(&t1_net, c.header + 8, 4);
                            memcpy(&t2_net, c.header + 12, 4);
                            memcpy(&len_net, c.header + 16, 4);

                            c.idx_net = idx_net;
                            c.date_net = date_net;
                            c.t1_net = t1_net;
                            c.t2_net = t2_net;
                            c.expected_len = ntohl(len_net);
                            c.msgbuf.clear();
                            c.recv_step = 1;
                        }
                        if (c.recv_step == 1) {
                            if (c.inbuf.size() < c.expected_len) break;
                            c.msgbuf.assign(c.inbuf.begin(), c.inbuf.begin() + c.expected_len);
                            c.inbuf.erase(0, c.expected_len);

                            // формируем строку безопасно (без _snprintf!)
                            uint32_t datev = ntohl(c.date_net);
                            int yyyy = datev / 10000;
                            int mm = (datev / 100) % 100;
                            int dd = datev % 100;
                            uint32_t t1v = ntohl(c.t1_net);
                            uint32_t t2v = ntohl(c.t2_net);
                            int h1 = t1v / 10000, m1 = (t1v / 100) % 100, s1 = t1v % 100;
                            int h2 = t2v / 10000, m2 = (t2v / 100) % 100, s2 = t2v % 100;

                            std::ostringstream oss;
                            oss << std::setfill('0')
                                << std::setw(2) << dd << "." << std::setw(2) << mm << "." << std::setw(4) << yyyy
                                << " " << std::setw(2) << h1 << ":" << std::setw(2) << m1 << ":" << std::setw(2) << s1
                                << " " << std::setw(2) << h2 << ":" << std::setw(2) << m2 << ":" << std::setw(2) << s2
                                << " " << c.msgbuf;

                            write_msg_txt(ipport_of(c.addr), oss.str());

                            send(c.s, OK2, 2, 0);

                            if (c.msgbuf == "stop") {
                                printf("Received stop from %s\n", ipport_of(c.addr).c_str());
                                close_all_and_exit();
                                return 0;
                            }
                            c.recv_step = 0; // новый заголовок
                        }
                    }
                    else {
                        break;
                    }
                }
            }
        }
    next_event:
        continue;
    }

    close_all_and_exit();
    return 0;
}
