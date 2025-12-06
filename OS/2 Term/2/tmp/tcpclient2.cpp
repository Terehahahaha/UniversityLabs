// tcpclient2.cpp
// Client for command "get"
// Linux (g++ 5.x)
// Build: g++ -std=c++11 -O2 -Wall tcpclient2.cpp -o tcpclient2
// Usage: ./tcpclient2 IP:PORT get FILENAME

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using uint = unsigned int;

ssize_t send_all(int s, const void* buf, size_t len) {
    size_t sent = 0;
    const char* p = (const char*)buf;
    while (sent < len) {
        ssize_t r = send(s, p + sent, len - sent, MSG_NOSIGNAL);
        if (r <= 0) return -1;
        sent += r;
    }
    return sent;
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: tcpclient2 IP:PORT get FILENAME\n";
        return 1;
    }
    std::string addrport = argv[1];
    std::string cmd = argv[2];
    std::string filename = argv[3];
    if (cmd != "get") {
        std::cerr << "Second arg must be get\n";
        return 1;
    }
    size_t colon = addrport.find(':');
    if (colon == std::string::npos) {
        std::cerr << "IP:PORT required\n";
        return 1;
    }
    std::string ip = addrport.substr(0, colon);
    std::string port = addrport.substr(colon + 1);

    struct addrinfo hints, * res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(ip.c_str(), port.c_str(), &hints, &res) != 0) {
        perror("getaddrinfo");
        return 1;
    }
    int sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock < 0) {
        perror("socket");
        freeaddrinfo(res);
        return 1;
    }
    if (connect(sock, res->ai_addr, res->ai_addrlen) != 0) {
        perror("connect");
        close(sock);
        freeaddrinfo(res);
        return 1;
    }
    freeaddrinfo(res);

    // send 'g','e','t'
    const char head[3] = { 'g','e','t' };
    if (send_all(sock, head, 3) < 0) {
        perror("send");
        close(sock);
        return 1;
    }

    std::ofstream fout(filename.c_str(), std::ios::binary);
    if (!fout) {
        std::cerr << "Cannot open output file\n";
        close(sock);
        return 1;
    }

    auto recv_exact = [&](void* p, size_t n)->bool {
        size_t got = 0;
        char* cp = (char*)p;
        while (got < n) {
            ssize_t r = recv(sock, cp + got, n - got, 0);
            if (r <= 0) return false;
            got += r;
        }
        return true;
    };

    // Now read messages until server closes connection
    while (true) {
        uint32_t buf4;

        if (!recv_exact(&buf4, 4)) break;
        (void)ntohl(buf4); // idx (ignored)

        if (!recv_exact(&buf4, 4)) break;
        uint32_t datev = ntohl(buf4);

        if (!recv_exact(&buf4, 4)) break;
        uint32_t t1v = ntohl(buf4);

        if (!recv_exact(&buf4, 4)) break;
        uint32_t t2v = ntohl(buf4);

        if (!recv_exact(&buf4, 4)) break;
        uint32_t len = ntohl(buf4);

        std::string message;
        if (len) {
            message.resize(len);
            if (!recv_exact(&message[0], len)) break;
        }

        // prepend SERVER_IP:PORT
        sockaddr_in peer;
        socklen_t plen = sizeof(peer);
        if (getpeername(sock, (sockaddr*)&peer, &plen) == 0) {
            unsigned int ipn = ntohl(peer.sin_addr.s_addr);
            char addrbuf[64];
            sprintf(addrbuf, "%u.%u.%u.%u:%u ",
                (ipn >> 24) & 0xFF,
                (ipn >> 16) & 0xFF,
                (ipn >> 8) & 0xFF,
                ipn & 0xFF,
                ntohs(peer.sin_port));
            fout << addrbuf;
        }
        else {
            fout << "0.0.0.0:0 ";
        }

        // reconstruct textual format dd.mm.yyyy hh:mm:ss hh:mm:ss Message
        int yyyy = datev / 10000;
        int mm = (datev / 100) % 100;
        int dd = datev % 100;
        int h1 = t1v / 10000, m1 = (t1v / 100) % 100, s1 = t1v % 100;
        int h2 = t2v / 10000, m2 = (t2v / 100) % 100, s2 = t2v % 100;


        char tb[128];
        snprintf(tb, sizeof(tb),
            "%02d.%02d.%04d %02d:%02d:%02d %02d:%02d:%02d ",
            dd, mm, yyyy, h1, m1, s1, h2, m2, s2);

        fout << tb << message << "\n";
    }

    fout.close();
    close(sock);
    return 0;
}