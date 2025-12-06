#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS

#include <windows.h>
#include <winsock2.h>
#include <mswsock.h>
#include <stdio.h>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "mswsock.lib")
#pragma comment(lib, "advapi32.lib")

#include "protocol.h"
#include "crypto.h"
#include "sysinfo.h"

#define MAX_CLIENTS (100)

typedef enum {
    ST_WAIT_PUBKEY_LEN = 0,
    ST_WAIT_PUBKEY,
    ST_WAIT_CMD_LEN,
    ST_WAIT_CMD_DATA
} CLIENT_STATE;

struct client_ctx
{
    int socket;
    CHAR buf_recv[PROTO_MAX_BUF]; // Буфер приема
    CHAR buf_send[PROTO_MAX_BUF]; // Буфер отправки
    unsigned int sz_recv;         // Принято данных
    unsigned int sz_send_total;   // Всего к отправке
    unsigned int sz_send;         // Уже отправлено

    OVERLAPPED overlap_recv;
    OVERLAPPED overlap_send;
    OVERLAPPED overlap_cancel;
    DWORD      flags_recv;

    // --- наше ---
    CRYPTO_CTX crypto;
    int        crypto_ready;      // сеансовый ключ готов
    CLIENT_STATE state;

    DWORD expected_len;           // ожидание (для pubkey/cmd)
    BYTE* tmp_blob;               // временный blob для pubkey/session, если надо
};

struct client_ctx g_ctxs[1 + MAX_CLIENTS];
int    g_accepted_socket;
HANDLE g_io_port;

// forward
void schedule_read(DWORD idx);
void schedule_write(DWORD idx);
void process_client_data(DWORD idx);
void handle_command(DWORD idx, const char* cmdline);
void close_client(DWORD idx);

// --- IOCP helpers из методички ---

void schedule_read(DWORD idx)
{
    WSABUF buf;
    buf.buf = g_ctxs[idx].buf_recv + g_ctxs[idx].sz_recv;
    buf.len = sizeof(g_ctxs[idx].buf_recv) - g_ctxs[idx].sz_recv;
    memset(&g_ctxs[idx].overlap_recv, 0, sizeof(OVERLAPPED));
    g_ctxs[idx].flags_recv = 0;
    if (WSARecv(g_ctxs[idx].socket, &buf, 1, NULL, &g_ctxs[idx].flags_recv,
        &g_ctxs[idx].overlap_recv, NULL) == SOCKET_ERROR)
    {
        int err = WSAGetLastError();
        if (err != WSA_IO_PENDING)
            printf("WSARecv error %d\n", err);
    }
}

void schedule_write(DWORD idx)
{
    WSABUF buf;
    buf.buf = g_ctxs[idx].buf_send + g_ctxs[idx].sz_send;
    buf.len = g_ctxs[idx].sz_send_total - g_ctxs[idx].sz_send;
    memset(&g_ctxs[idx].overlap_send, 0, sizeof(OVERLAPPED));
    if (WSASend(g_ctxs[idx].socket, &buf, 1, NULL, 0,
        &g_ctxs[idx].overlap_send, NULL) == SOCKET_ERROR)
    {
        int err = WSAGetLastError();
        if (err != WSA_IO_PENDING)
            printf("WSASend error %d\n", err);
    }
}

// Функция добавляет новое принятое подключение клиента (как в методичке)
void add_accepted_connection()
{
    DWORD i;
    for (i = 1; i < sizeof(g_ctxs) / sizeof(g_ctxs[0]); i++)
    {
        if (g_ctxs[i].socket == 0)
        {
            unsigned int ip = 0;
            struct sockaddr_in* local_addr = 0, * remote_addr = 0;
            int local_addr_sz, remote_addr_sz;

            GetAcceptExSockaddrs(g_ctxs[0].buf_recv, g_ctxs[0].sz_recv,
                sizeof(struct sockaddr_in) + 16,
                sizeof(struct sockaddr_in) + 16,
                (struct sockaddr**)&local_addr, &local_addr_sz,
                (struct sockaddr**)&remote_addr, &remote_addr_sz);
            if (remote_addr)
                ip = ntohl(remote_addr->sin_addr.s_addr);

            printf(" connection %u created, remote IP: %u.%u.%u.%u\n",
                i,
                (ip >> 24) & 0xff, (ip >> 16) & 0xff,
                (ip >> 8) & 0xff, (ip) & 0xff);

            g_ctxs[i].socket = g_accepted_socket;

            // связываем сокет с IOCP
            if (NULL == CreateIoCompletionPort((HANDLE)g_ctxs[i].socket,
                g_io_port, i, 0))
            {
                printf("CreateIoCompletionPort(client) error: %x\n", GetLastError());
                closesocket(g_accepted_socket);
                g_ctxs[i].socket = 0;
                return;
            }

            // инициализация крипты и состояния
            if (!crypto_init(&g_ctxs[i].crypto))
                printf("crypto_init failed\n");
            g_ctxs[i].crypto_ready = 0;
            g_ctxs[i].state = ST_WAIT_PUBKEY_LEN;
            g_ctxs[i].sz_recv = 0;
            g_ctxs[i].sz_send = 0;
            g_ctxs[i].sz_send_total = 0;
            g_ctxs[i].expected_len = 0;
            g_ctxs[i].tmp_blob = NULL;

            schedule_read(i);
            return;
        }
    }

    // нет свободного места
    closesocket(g_accepted_socket);
    g_accepted_socket = 0;
}

void schedule_accept()
{
    g_accepted_socket = WSASocket(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED);
    memset(&g_ctxs[0].overlap_recv, 0, sizeof(OVERLAPPED));

    AcceptEx(g_ctxs[0].socket,
        g_accepted_socket,
        g_ctxs[0].buf_recv,
        0,
        sizeof(struct sockaddr_in) + 16,
        sizeof(struct sockaddr_in) + 16,
        NULL,
        &g_ctxs[0].overlap_recv);
}

void close_client(DWORD idx)
{
    if (g_ctxs[idx].socket)
    {
        closesocket(g_ctxs[idx].socket);
        g_ctxs[idx].socket = 0;
    }
    if (g_ctxs[idx].tmp_blob)
    {
        LocalFree(g_ctxs[idx].tmp_blob);
        g_ctxs[idx].tmp_blob = NULL;
    }
    crypto_free(&g_ctxs[idx].crypto);
    memset(&g_ctxs[idx], 0, sizeof(g_ctxs[idx]));
    printf(" connection %u closed\n", idx);
}

// обработка данных клиента в g_ctxs[idx].buf_recv (sz_recv байт)
void process_client_data(DWORD idx)
{
    struct client_ctx* ctx = &g_ctxs[idx];

    while (1)
    {
        if (ctx->state == ST_WAIT_PUBKEY_LEN)
        {
            if (ctx->sz_recv < 4) return;
            DWORD len = proto_read_u32((BYTE*)ctx->buf_recv);
            if (len == 0 || len > PROTO_MAX_BUF)
            {
                printf("bad pubkey len\n");
                close_client(idx);
                return;
            }
            ctx->expected_len = len;

            // сдвигаем буфер
            memmove(ctx->buf_recv, ctx->buf_recv + 4, ctx->sz_recv - 4);
            ctx->sz_recv -= 4;

            ctx->state = ST_WAIT_PUBKEY;
        }
        else if (ctx->state == ST_WAIT_PUBKEY)
        {
            if (ctx->sz_recv < ctx->expected_len) return;

            // импортируем публичный ключ клиента
            if (!crypto_server_import_client_pub(&ctx->crypto,
                (BYTE*)ctx->buf_recv,
                ctx->expected_len) ||
                !crypto_server_gen_session_key(&ctx->crypto))
            {
                printf("crypto handshake (server) failed\n");
                close_client(idx);
                return;
            }

            // экспортируем сеансовый ключ, зашифрованный RSA
            BYTE* sess_blob = NULL;
            DWORD sess_len = 0;
            if (!crypto_server_export_session_encrypted(&ctx->crypto,
                &sess_blob, &sess_len))
            {
                printf("export session failed\n");
                close_client(idx);
                return;
            }

            // формируем ответ: [len][blob]
            DWORD total_len = sess_len + 4;
            proto_write_u32((BYTE*)ctx->buf_send, sess_len);
            memcpy(ctx->buf_send + 4, sess_blob, sess_len);
            LocalFree(sess_blob);

            ctx->sz_send = 0;
            ctx->sz_send_total = total_len;
            ctx->crypto_ready = 1;
            ctx->state = ST_WAIT_CMD_LEN; // после отправки будем ждать команду

            schedule_write(idx);

            // сдвигаем буфер (если что-то осталось после pubkey)
            memmove(ctx->buf_recv,
                ctx->buf_recv + ctx->expected_len,
                ctx->sz_recv - ctx->expected_len);
            ctx->sz_recv -= ctx->expected_len;
            ctx->expected_len = 0;
        }
        else if (ctx->state == ST_WAIT_CMD_LEN)
        {
            if (!ctx->crypto_ready) {
                printf("cmd before crypto_ready\n");
                close_client(idx);
                return;
            }
            if (ctx->sz_recv < 4) return;
            DWORD enc_len = proto_read_u32((BYTE*)ctx->buf_recv);
            if (enc_len == 0 || enc_len > PROTO_MAX_BUF - 4)
            {
                printf("bad enc_len\n");
                close_client(idx);
                return;
            }
            ctx->expected_len = enc_len;

            memmove(ctx->buf_recv, ctx->buf_recv + 4, ctx->sz_recv - 4);
            ctx->sz_recv -= 4;

            ctx->state = ST_WAIT_CMD_DATA;
        }
        else if (ctx->state == ST_WAIT_CMD_DATA)
        {
            if (ctx->sz_recv < ctx->expected_len) return;

            BYTE buf[PROTO_MAX_BUF];
            memcpy(buf, ctx->buf_recv, ctx->expected_len);
            DWORD dlen = ctx->expected_len;

            if (!crypto_decrypt(&ctx->crypto, buf, &dlen))
            {
                printf("decrypt failed\n");
                close_client(idx);
                return;
            }

            buf[dlen] = 0;
            printf(" connection %u command: %s\n", idx, buf);

            handle_command(idx, (char*)buf);

            // сдвигаем остаток (если клиент прислал несколько команд)
            memmove(ctx->buf_recv,
                ctx->buf_recv + ctx->expected_len,
                ctx->sz_recv - ctx->expected_len);
            ctx->sz_recv -= ctx->expected_len;
            ctx->expected_len = 0;
            ctx->state = ST_WAIT_CMD_LEN;
        }
        else
        {
            return;
        }
    }
}

void handle_command(DWORD idx, const char* cmdline)
{
    struct client_ctx* ctx = &g_ctxs[idx];

    char response[PROTO_MAX_BUF];
    const char* sep = strchr(cmdline, '|');
    char cmd[32] = { 0 };
    const char* arg = NULL;

    if (sep)
    {
        size_t n = sep - cmdline;
        if (n >= sizeof(cmd)) n = sizeof(cmd) - 1;
        memcpy(cmd, cmdline, n);
        arg = sep + 1;
    }
    else
    {
        strncpy(cmd, cmdline, sizeof(cmd) - 1);
    }

    if (strcmp(cmd, CMD_OS) == 0)
        sysinfo_get_os(response, sizeof(response));
    else if (strcmp(cmd, CMD_TIME) == 0)
        sysinfo_get_time(response, sizeof(response));
    else if (strcmp(cmd, CMD_UPTIME) == 0)
        sysinfo_get_uptime(response, sizeof(response));
    else if (strcmp(cmd, CMD_MEM) == 0)
        sysinfo_get_mem(response, sizeof(response));
    else if (strcmp(cmd, CMD_DISKS) == 0)
        sysinfo_get_disks(response, sizeof(response));
    else if (strcmp(cmd, CMD_PERMS) == 0 && arg)
        sysinfo_get_perms(arg, response, sizeof(response));
    else if (strcmp(cmd, CMD_OWNER) == 0 && arg)
        sysinfo_get_owner(arg, response, sizeof(response));
    else
        snprintf(response, sizeof(response), "ERR|Unknown command");

    // шифруем ответ: [len][cipher]
    BYTE buf[PROTO_MAX_BUF];
    DWORD len = (DWORD)strlen(response);
    if (len > PROTO_MAX_BUF - 4) len = PROTO_MAX_BUF - 4;

    memcpy(buf + 4, response, len);
    DWORD enc_len = len;
    if (!crypto_encrypt(&ctx->crypto, buf + 4, &enc_len, PROTO_MAX_BUF - 4))
    {
        printf("encrypt failed\n");
        close_client(idx);
        return;
    }
    proto_write_u32(buf, enc_len);

    memcpy(ctx->buf_send, buf, enc_len + 4);
    ctx->sz_send = 0;
    ctx->sz_send_total = enc_len + 4;

    schedule_write(idx);
}

// основной цикл IOCP из методички, но без закрытия после каждого send
void io_serv()
{
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0)
    {
        printf("WSAStartup error\n");
        return;
    }

    struct sockaddr_in addr;
    SOCKET s = WSASocket(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED);

    g_io_port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
    if (NULL == g_io_port)
    {
        printf("CreateIoCompletionPort error: %x\n", GetLastError());
        return;
    }

    memset(g_ctxs, 0, sizeof(g_ctxs));
    memset(&addr, 0, sizeof(addr));

    addr.sin_family = AF_INET;
    addr.sin_port = htons(9000);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(s, (struct sockaddr*)&addr, sizeof(addr)) < 0 || listen(s, SOMAXCONN) < 0)
    {
        printf("bind/listen error\n");
        return;
    }
    printf("Listening: %hu\n", ntohs(addr.sin_port));

    if (NULL == CreateIoCompletionPort((HANDLE)s, g_io_port, 0, 0))
    {
        printf("CreateIoCompletionPort(listen) error: %x\n", GetLastError());
        return;
    }
    g_ctxs[0].socket = (int)s;

    schedule_accept();

    while (1)
    {
        DWORD transferred;
        ULONG_PTR key;
        OVERLAPPED* lp_overlap;

        BOOL b = GetQueuedCompletionStatus(g_io_port, &transferred, &key, &lp_overlap, INFINITE);
        if (!b)
        {
            // ошибка на IOCP
            if (lp_overlap && key != 0)
                close_client((DWORD)key);
            continue;
        }

        if (key == 0)
        {
            // событие для прослушивающего сокета (AcceptEx)
            g_ctxs[0].sz_recv += transferred;
            add_accepted_connection();
            g_ctxs[0].sz_recv = 0;
            schedule_accept();
        }
        else
        {
            DWORD idx = (DWORD)key;
            if (transferred == 0)
            {
                // соединение разорвано
                close_client(idx);
                continue;
            }

            if (&g_ctxs[idx].overlap_recv == lp_overlap)
            {
                g_ctxs[idx].sz_recv += transferred;
                process_client_data(idx);
                schedule_read(idx);
            }
            else if (&g_ctxs[idx].overlap_send == lp_overlap)
            {
                g_ctxs[idx].sz_send += transferred;
                if (g_ctxs[idx].sz_send < g_ctxs[idx].sz_send_total && transferred > 0)
                {
                    schedule_write(idx);
                }
                // иначе просто ждём новые команды (schedule_read уже запущен)
            }
            else if (&g_ctxs[idx].overlap_cancel == lp_overlap)
            {
                close_client(idx);
            }
        }
    }
}

int main()
{
    io_serv();
    return 0;
}
