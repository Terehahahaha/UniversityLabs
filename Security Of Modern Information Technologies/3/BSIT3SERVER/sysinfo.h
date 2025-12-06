#ifndef SYSINFO_H
#define SYSINFO_H

#include <windows.h>

int sysinfo_get_os(char* out, size_t out_sz);
int sysinfo_get_time(char* out, size_t out_sz);
int sysinfo_get_uptime(char* out, size_t out_sz);
int sysinfo_get_mem(char* out, size_t out_sz);
int sysinfo_get_disks(char* out, size_t out_sz);
int sysinfo_get_perms(const char* path, char* out, size_t out_sz);
int sysinfo_get_owner(const char* path, char* out, size_t out_sz);

#endif
