#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <windows.h>

#define PROTO_MAX_BUF 4096

// Команды
#define CMD_OS      "OS"
#define CMD_TIME    "TIME"
#define CMD_UPTIME  "UPTIME"
#define CMD_MEM     "MEM"
#define CMD_DISKS   "DISKS"
#define CMD_PERMS   "PERMS"   // PERMS|C:\path\file
#define CMD_OWNER   "OWNER"   // OWNER|C:\path\file

// Формат шифрованного сообщения:
// [uint32_le length][length bytes of ciphertext]

static inline DWORD proto_read_u32(const BYTE* p) {
    return ((DWORD)p[0]) |
        ((DWORD)p[1] << 8) |
        ((DWORD)p[2] << 16) |
        ((DWORD)p[3] << 24);
}

static inline void proto_write_u32(BYTE* p, DWORD v) {
    p[0] = (BYTE)(v & 0xFF);
    p[1] = (BYTE)((v >> 8) & 0xFF);
    p[2] = (BYTE)((v >> 16) & 0xFF);
    p[3] = (BYTE)((v >> 24) & 0xFF);
}

#endif
