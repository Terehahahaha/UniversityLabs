// tcpserver.cpp
// Windows, MSVC 2010
// Build as Win32 Console project (link ws2_32.lib).
// Non-blocking sockets, uses WSAEvents.

#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <vector>
#include <string>
#include <map>
#include <iostream>
#include <fstream>

#pragma comment(lib, "ws2_32.lib")

struct Client {
    SOCKET s;
    std::string inbuf;
    char cmd[4];
    enum State { CMD, RECV_MSG } state;

    // для пошагового приёма сообщений
    int recv_step;       // 0 = ждём заголовок, 1 = ждём тело
    char header[20];     // буфер заголовка
    uint32_t date_net, t1_net, t2_net;
    uint32_t expected_len;
    std::string msgbuf;

    sockaddr_in addr;

    Client() : s(INVALID_SOCKET), state(CMD), recv_step(0), expected_len(0) {}
};

static std::map<WSAEVENT, Client> clients;
static SOCKET listen_sock = INVALID_SOCKET;
static WSAEVENT listen_event = NULL;
static const char OK2[] = { 'o','k' };

void write_msg_txt(const std::string& ipport, const std::string& line) {
    std::ofstream f("msg.txt", std::ios::app);
    if (f) {
        f << ipport << " " << line << "\n";
    }
}

std::string ipport_of(const sockaddr_in& a) {
    char buf[64];
    unsigned int ip = ntohl(a.sin_addr.s_addr);
    sprintf(buf, "%u.%u.%u.%u:%u",
        (ip >> 24) & 0xFF, (ip >> 16) & 0xFF,
        (ip >> 8) & 0xFF, ip & 0xFF,
        ntohs(a.sin_port));
    return std::string(buf);
}

void close_all_and_exit() {
    for (auto& pr : clients) {
        if (pr.second.s != INVALID_SOCKET) {
            closesocket(pr.second.s);
        }
        if (pr.first) WSACloseEvent(pr.first);
    }
    clients.clear();
    if (listen_sock != INVALID_SOCKET) closesocket(listen_sock);
    if (listen_event) WSACloseEvent(listen_event);
    WSACleanup();
    exit(0);
}

int main(int argc, char** argv) {
    if (argc != 2) {
        printf("Usage: tcpserver PORT\n");
        return 1;
    }
    int port = atoi(argv[1]);

    WSADATA wsd;
    if (WSAStartup(MAKEWORD(2, 2), &wsd) != 0) {
        printf("WSAStartup failed\n");
        return 1;
    }

    listen_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_sock == INVALID_SOCKET) {
        printf("socket() failed\n");
        WSACleanup();
        return 1;
    }

    sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(listen_sock, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        printf("bind() failed\n");
        closesocket(listen_sock);
        WSACleanup();
        return 1;
    }
    if (listen(listen_sock, SOMAXCONN) == SOCKET_ERROR) {
        printf("listen() failed\n");
        closesocket(listen_sock);
        WSACleanup();
        return 1;
    }

    listen_event = WSACreateEvent();
    WSAEventSelect(listen_sock, listen_event, FD_ACCEPT);

    std::vector<WSAEVENT> events;
    events.push_back(listen_event);

    printf("Listening on port %d\n", port);

    while (true) {
        DWORD idx = WSAWaitForMultipleEvents((DWORD)events.size(), events.data(), FALSE, 1000, FALSE);
        if (idx == WSA_WAIT_TIMEOUT) continue;
        if (idx == WSA_WAIT_FAILED) break;

        DWORD base = idx - WSA_WAIT_EVENT_0;
        WSAResetEvent(events[base]);

        if (events[base] == listen_event) {
            WSANETWORKEVENTS ne;
            if (WSAEnumNetworkEvents(listen_sock, listen_event, &ne) == 0) {
                if (ne.lNetworkEvents & FD_ACCEPT) {
                    while (true) {
                        sockaddr_in cliaddr; int len = sizeof(cliaddr);
                        SOCKET cs = accept(listen_sock, (sockaddr*)&cliaddr, &len);
                        if (cs == INVALID_SOCKET) break;
                        u_long mode = 1; ioctlsocket(cs, FIONBIO, &mode);
                        WSAEVENT ev = WSACreateEvent();
                        WSAEventSelect(cs, ev, FD_READ | FD_CLOSE);
                        events.push_back(ev);
                        Client c;
                        c.s = cs;
                        c.state = Client::CMD;
                        c.recv_step = 0;
                        c.addr = cliaddr;
                        clients[ev] = c;
                        printf("New client %s\n", ipport_of(cliaddr).c_str());
                    }
                }
            }
        }
        else {
            WSAEVENT ev = events[base];
            auto it = clients.find(ev);
            if (it == clients.end()) continue;
            Client& c = it->second;

            WSANETWORKEVENTS ne;
            if (WSAEnumNetworkEvents(c.s, ev, &ne) != 0) {
                closesocket(c.s);
                WSACloseEvent(ev);
                clients.erase(ev);
                events.erase(events.begin() + base);
                continue;
            }

            if (ne.lNetworkEvents & FD_READ) {
                char buf[4096];
                while (true) {
                    int r = recv(c.s, buf, sizeof(buf), 0);
                    if (r > 0) c.inbuf.append(buf, buf + r);
                    else if (r == SOCKET_ERROR) {
                        int e = WSAGetLastError();
                        if (e == WSAEWOULDBLOCK) break;
                        r = 0; break;
                    }
                    else break;
                }

                bool need_close = false;
                while (true) {
                    if (c.state == Client::CMD) {
                        if (c.inbuf.size() < 3) break;
                        c.cmd[0] = c.inbuf[0]; c.cmd[1] = c.inbuf[1]; c.cmd[2] = c.inbuf[2]; c.cmd[3] = 0;
                        c.inbuf.erase(0, 3);
                        if (memcmp(c.cmd, "put", 3) == 0) {
                            c.state = Client::RECV_MSG;
                            c.recv_step = 0;
                        }
                        else if (memcmp(c.cmd, "get", 3) == 0) {
                            // Реализация "get" (отправка msg.txt) может быть добавлена здесь
                            need_close = true;
                            break;
                        }
                        else {
                            need_close = true;
                            break;
                        }
                    }
                    else if (c.state == Client::RECV_MSG) {
                        bool again = true;
                        while (again) {
                            again = false;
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

                                uint32_t datev = ntohl(c.date_net);
                                int yyyy = datev / 10000;
                                int mm = (datev / 100) % 100;
                                int dd = datev % 100;
                                uint32_t t1v = ntohl(c.t1_net);
                                uint32_t t2v = ntohl(c.t2_net);
                                int h1 = t1v / 10000, m1 = (t1v / 100) % 100, s1 = t1v % 100;
                                int h2 = t2v / 10000, m2 = (t2v / 100) % 100, s2 = t2v % 100;

                                char linebuf[4096];
                                snprintf(linebuf, sizeof(linebuf),
                                    "%02d.%02d.%04d %02d:%02d:%02d %02d:%02d:%02d %s",
                                    dd, mm, yyyy, h1, m1, s1, h2, m2, s2, c.msgbuf.c_str());
                                std::string txtline(linebuf);

                                std::string ipprt = ipport_of(c.addr);
                                write_msg_txt(ipprt, txtline);

                                send(c.s, OK2, 2, 0);

                                if (c.msgbuf == "stop") {
                                    printf("Received stop from %s\n", ipprt.c_str());
                                    close_all_and_exit();
                                    return 0;
                                }

                                c.recv_step = 0;
                                again = true;
                            }
                        }
                        break;
                    }
                }
                if (need_close) {
                    closesocket(c.s);
                    WSACloseEvent(ev);
                    for (size_t i = 0; i < events.size(); ++i)
                        if (events[i] == ev) { events.erase(events.begin() + i); break; }
                    clients.erase(ev);
                }
            }

            if (ne.lNetworkEvents & FD_CLOSE) {
                closesocket(c.s);
                WSACloseEvent(ev);
                for (size_t i = 0; i < events.size(); ++i)
                    if (events[i] == ev) { events.erase(events.begin() + i); break; }
                clients.erase(ev);
            }
        }
    }

    for (auto& pr : clients) {
        if (pr.second.s != INVALID_SOCKET) closesocket(pr.second.s);
        WSACloseEvent(pr.first);
    }
    if (listen_sock != INVALID_SOCKET) closesocket(listen_sock);
    if (listen_event) WSACloseEvent(listen_event);
    WSACleanup();
    return 0;
}
