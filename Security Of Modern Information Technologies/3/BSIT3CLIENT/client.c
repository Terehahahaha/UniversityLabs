#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS

#include <winsock2.h>
#include <windows.h>
#include <process.h>
#include <stdio.h>
#include <locale.h>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "advapi32.lib")

#include "protocol.h"
#include "crypto.h"

#define MAX_CONNECTIONS 8

typedef struct _CONNECTION {
    int         in_use;        // слот занят
    int         id;            // номер соединения (1..N для пользователя)
    char        ip[64];        // IP сервера
    SOCKET      s;             // сокет
    CRYPTO_CTX  crypto;        // криптоконтекст
    HANDLE      thread;        // поток-приёмник
    volatile LONG running;     // 1 пока поток работает
} CONNECTION;

CONNECTION g_conns[MAX_CONNECTIONS];
CRITICAL_SECTION g_print_cs;    // чтобы не мешались printf из потоков

// ---------------------------------------------------------
// Печать (синхронизированная между потоками)
// ---------------------------------------------------------
void safe_printf(const char* fmt, ...)
{
    EnterCriticalSection(&g_print_cs);
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    LeaveCriticalSection(&g_print_cs);
}

// ---------------------------------------------------------
// Поток приёма ответов от одного сервера
// ---------------------------------------------------------
unsigned __stdcall recv_thread(void* param)
{
    CONNECTION* c = (CONNECTION*)param;
    BYTE buf[PROTO_MAX_BUF];

    safe_printf("[#%d %s] recv thread started\n", c->id, c->ip);

    while (c->running)
    {
        // читаем длину
        int r = recv(c->s, (char*)buf, 4, MSG_WAITALL);
        if (r <= 0) {
            safe_printf("[#%d %s] connection closed (len recv = %d)\n",
                c->id, c->ip, r);
            break;
        }
        DWORD enc_len = proto_read_u32(buf);
        if (enc_len == 0 || enc_len > PROTO_MAX_BUF) {
            safe_printf("[#%d %s] bad enc_len = %u\n",
                c->id, c->ip, enc_len);
            break;
        }

        // читаем тело
        r = recv(c->s, (char*)buf, enc_len, MSG_WAITALL);
        if (r <= 0 || (DWORD)r != enc_len) {
            safe_printf("[#%d %s] body recv failed (r=%d, need=%u)\n",
                c->id, c->ip, r, enc_len);
            break;
        }

        DWORD dlen = enc_len;
        if (!crypto_decrypt(&c->crypto, buf, &dlen)) {
            safe_printf("[#%d %s] decrypt failed\n", c->id, c->ip);
            break;
        }
        buf[dlen] = 0;

        safe_printf("[#%d %s] < %s\n", c->id, c->ip, buf);
    }

    c->running = 0;
    if (c->s != INVALID_SOCKET) {
        closesocket(c->s);
        c->s = INVALID_SOCKET;
    }
    safe_printf("[#%d %s] recv thread finished\n", c->id, c->ip);
    return 0;
}

// ---------------------------------------------------------
// Отправка одной команды на выбранный сервер
// ---------------------------------------------------------
BOOL send_command(CONNECTION* c, const char* line)
{
    if (!c || !c->in_use || !c->running || c->s == INVALID_SOCKET) {
        printf("Соединение недоступно\n");
        return FALSE;
    }

    BYTE sendbuf[PROTO_MAX_BUF];
    DWORD len = (DWORD)strlen(line);
    if (len > PROTO_MAX_BUF - 4)
        len = PROTO_MAX_BUF - 4;

    memcpy(sendbuf + 4, line, len);
    DWORD enc_len = len;
    if (!crypto_encrypt(&c->crypto, sendbuf + 4, &enc_len,
        PROTO_MAX_BUF - 4))
    {
        printf("encrypt failed\n");
        return FALSE;
    }

    proto_write_u32(sendbuf, enc_len);
    int to_send = enc_len + 4;
    int sent = send(c->s, (const char*)sendbuf, to_send, 0);
    if (sent != to_send) {
        printf("send failed (sent=%d need=%d)\n", sent, to_send);
        return FALSE;
    }
    return TRUE;
}

// ---------------------------------------------------------
// Создание нового подключения к серверу (включая handshake)
// ---------------------------------------------------------
int add_connection(const char* ip)
{
    int slot = -1;
    for (int i = 0; i < MAX_CONNECTIONS; ++i) {
        if (!g_conns[i].in_use) {
            slot = i;
            break;
        }
    }
    if (slot == -1) {
        printf("Нет свободных слотов (MAX_CONNECTIONS=%d)\n", MAX_CONNECTIONS);
        return -1;
    }

    CONNECTION* c = &g_conns[slot];
    ZeroMemory(c, sizeof(*c));

    c->in_use = 1;
    c->id = slot + 1;
    strncpy(c->ip, ip, sizeof(c->ip) - 1);
    c->ip[sizeof(c->ip) - 1] = 0;
    c->s = INVALID_SOCKET;

    if (!crypto_init(&c->crypto)) {
        printf("crypto_init failed\n");
        c->in_use = 0;
        return -1;
    }
    if (!crypto_client_gen_rsa(&c->crypto)) {
        printf("RSA gen failed\n");
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }

    BYTE* pub_blob = NULL;
    DWORD pub_len = 0;
    if (!crypto_client_export_public(&c->crypto, &pub_blob, &pub_len)) {
        printf("export public failed\n");
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }

    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        printf("socket failed\n");
        LocalFree(pub_blob);
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }

    SOCKADDR_IN addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(9000);
    addr.sin_addr.s_addr = inet_addr(ip);

    if (connect(s, (SOCKADDR*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        printf("connect to %s failed: %d\n", ip, WSAGetLastError());
        LocalFree(pub_blob);
        closesocket(s);
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }

    // ---- Handshake: отправка публичного ключа ----
    BYTE buf[PROTO_MAX_BUF];

    proto_write_u32(buf, pub_len);
    if (send(s, (const char*)buf, 4, 0) != 4 ||
        send(s, (const char*)pub_blob, pub_len, 0) != (int)pub_len)
    {
        printf("send pubkey failed\n");
        LocalFree(pub_blob);
        closesocket(s);
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }
    LocalFree(pub_blob);

    // ---- Получение зашифрованного сеансового ключа ----
    int r = recv(s, (char*)buf, 4, MSG_WAITALL);
    if (r != 4) {
        printf("recv sess len failed\n");
        closesocket(s);
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }
    DWORD sess_len = proto_read_u32(buf);
    if (sess_len == 0 || sess_len > PROTO_MAX_BUF) {
        printf("bad sess_len\n");
        closesocket(s);
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }

    r = recv(s, (char*)buf, sess_len, MSG_WAITALL);
    if (r != (int)sess_len) {
        printf("recv sess blob failed\n");
        closesocket(s);
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }

    if (!crypto_client_import_session(&c->crypto, buf, sess_len)) {
        printf("import session failed\n");
        closesocket(s);
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }

    c->s = s;
    c->running = 1;

    unsigned tid;
    c->thread = (HANDLE)_beginthreadex(
        NULL, 0, recv_thread, c, 0, &tid);

    if (!c->thread) {
        printf("beginthreadex failed\n");
        c->running = 0;
        closesocket(s);
        c->s = INVALID_SOCKET;
        crypto_free(&c->crypto);
        c->in_use = 0;
        return -1;
    }

    printf("Подключение #%d к %s установлено, handshake OK\n",
        c->id, c->ip);
    return slot;
}

// ---------------------------------------------------------
// Отключение соединения
// ---------------------------------------------------------
void close_connection(CONNECTION* c)
{
    if (!c->in_use)
        return;

    c->running = 0;
    if (c->s != INVALID_SOCKET) {
        shutdown(c->s, SD_BOTH);
        closesocket(c->s);
        c->s = INVALID_SOCKET;
    }
    if (c->thread) {
        WaitForSingleObject(c->thread, 2000);
        CloseHandle(c->thread);
        c->thread = NULL;
    }
    crypto_free(&c->crypto);
    c->in_use = 0;

    printf("Соединение #%d (%s) закрыто\n", c->id, c->ip);
}

// ---------------------------------------------------------
// main с меню
// ---------------------------------------------------------
int main(void)
{
    char* locale = setlocale(LC_ALL, "");
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        printf("WSAStartup failed\n");
        return 1;
    }

    InitializeCriticalSection(&g_print_cs);
    ZeroMemory(g_conns, sizeof(g_conns));

    char line[256];
    int active = -1;

    // Первое подключение (по желанию)
    printf("Введите IP первого сервера (Enter — пропустить): ");
    if (fgets(line, sizeof(line), stdin)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] != 0) {
            int idx = add_connection(line);
            if (idx >= 0)
                active = idx;
        }
    }

    while (1) {
        Sleep(1000);
        printf("\n====== МЕНЮ КЛИЕНТА ======\n");
        printf("1) Подключить новый сервер\n");
        printf("2) Показать соединения\n");
        printf("3) Выбрать активное соединение\n");
        printf("4) Отправить команду на активный сервер\n");
        printf("5) Отключить соединение\n");
        printf("0) Выход\n");
        printf("> ");

        if (!fgets(line, sizeof(line), stdin))
            break;

        int choice = atoi(line);

        if (choice == 0) {
            break;
        }
        else if (choice == 1) {
            printf("IP сервера: ");
            if (!fgets(line, sizeof(line), stdin)) continue;
            line[strcspn(line, "\r\n")] = 0;
            if (line[0] == 0) continue;
            int idx = add_connection(line);
            if (idx >= 0 && active == -1)
                active = idx;

        }
        else if (choice == 2) {
            printf("Текущие соединения:\n");
            for (int i = 0; i < MAX_CONNECTIONS; ++i) {
                if (g_conns[i].in_use) {
                    printf("  #%d: %s [%s]%s\n",
                        g_conns[i].id,
                        g_conns[i].ip,
                        g_conns[i].running ? "ONLINE" : "OFFLINE",
                        (i == active) ? "  (active)" : "");
                }
            }

        }
        else if (choice == 3) {
            printf("Введите номер соединения: ");
            if (!fgets(line, sizeof(line), stdin)) continue;
            int num = atoi(line);
            if (num <= 0 || num > MAX_CONNECTIONS ||
                !g_conns[num - 1].in_use)
            {
                printf("Нет такого соединения\n");
            }
            else {
                active = num - 1;
                printf("Активное соединение теперь #%d (%s)\n",
                    g_conns[active].id, g_conns[active].ip);
            }

        }
        else if (choice == 4) {
            if (active < 0 || !g_conns[active].in_use) {
                printf("Нет активного соединения\n");
                continue;
            }
            printf("Команда (OS, TIME, UPTIME, MEM, DISKS, "
                "PERMS|path, OWNER|path; 'exit' — назад): ");
            if (!fgets(line, sizeof(line), stdin)) continue;
            line[strcspn(line, "\r\n")] = 0;
            if (strcmp(line, "exit") == 0)
                continue;
            if (line[0] == 0)
                continue;
            send_command(&g_conns[active], line);

        }
        else if (choice == 5) {
            printf("Номер соединения для отключения (0 — активное): ");
            if (!fgets(line, sizeof(line), stdin)) continue;
            int num = atoi(line);
            int idx;
            if (num == 0)
                idx = active;
            else
                idx = num - 1;

            if (idx < 0 || idx >= MAX_CONNECTIONS ||
                !g_conns[idx].in_use)
            {
                printf("Нет такого соединения\n");
            }
            else {
                close_connection(&g_conns[idx]);
                if (idx == active)
                    active = -1;
            }
        }
        else {
            printf("Неизвестный пункт меню\n");
        }
    }

    // очистка
    for (int i = 0; i < MAX_CONNECTIONS; ++i)
        close_connection(&g_conns[i]);

    DeleteCriticalSection(&g_print_cs);
    WSACleanup();
    return 0;
}
