#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#pragma warning(disable : 4996)
#include "sysinfo.h"
#include <stdio.h>
#include <aclapi.h>
#include <sddl.h>

int sysinfo_get_os(char* out, size_t out_sz)
{
    OSVERSIONINFOEXA osvi;
    ZeroMemory(&osvi, sizeof(osvi));
    osvi.dwOSVersionInfoSize = sizeof(osvi);

    if (!GetVersionExA((OSVERSIONINFOA*)&osvi))
        return snprintf(out, out_sz, "ERR|GetVersionEx failed");

    return snprintf(out, out_sz,
        "OK|Windows %lu.%lu build %lu",
        osvi.dwMajorVersion,
        osvi.dwMinorVersion,
        osvi.dwBuildNumber);
}

int sysinfo_get_time(char* out, size_t out_sz)
{
    SYSTEMTIME st;
    GetSystemTime(&st);

    return snprintf(out, out_sz,
        "OK|%04u-%02u-%02u %02u:%02u:%02u",
        st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond);
}

int sysinfo_get_uptime(char* out, size_t out_sz)
{
    ULONGLONG ms = GetTickCount64();
    ULONGLONG total_sec = ms / 1000;
    ULONGLONG days = total_sec / (24 * 3600);
    ULONGLONG rem = total_sec % (24 * 3600);
    ULONGLONG hours = rem / 3600;
    rem %= 3600;
    ULONGLONG mins = rem / 60;
    ULONGLONG secs = rem % 60;

    return snprintf(out, out_sz,
        "OK|%llu days %llu:%02llu:%02llu",
        days, hours, mins, secs);
}

int sysinfo_get_mem(char* out, size_t out_sz)
{
    MEMORYSTATUSEX st;
    st.dwLength = sizeof(st);
    if (!GlobalMemoryStatusEx(&st))
        return snprintf(out, out_sz, "ERR|GlobalMemoryStatusEx failed");

    return snprintf(out, out_sz,
        "OK|load=%lu%%;phys_total=%llu;phys_free=%llu;virt_total=%llu;virt_free=%llu",
        st.dwMemoryLoad,
        (unsigned long long)st.ullTotalPhys,
        (unsigned long long)st.ullAvailPhys,
        (unsigned long long)st.ullTotalVirtual,
        (unsigned long long)st.ullAvailVirtual);
}

int sysinfo_get_disks(char* out, size_t out_sz)
{
    DWORD drives = GetLogicalDrives();
    char* p = out;
    char* end = out + out_sz;

    int w = snprintf(p, end - p, "OK|");
    if (w < 0) return w;
    p += w;

    for (int i = 0; i < 26; ++i)
    {
        if (!(drives & (1 << i))) continue;

        char root[4] = { (char)('A' + i), ':', '\\', 0 };

        UINT type = GetDriveTypeA(root);
        if (type != DRIVE_FIXED && type != DRIVE_REMOTE && type != DRIVE_REMOVABLE)
            continue;

        ULARGE_INTEGER free_avail, total, free_total;
        if (!GetDiskFreeSpaceExA(root, &free_avail, &total, &free_total))
            continue;

        const char* type_str = "UNKNOWN";
        if (type == DRIVE_FIXED)    type_str = "FIXED";
        else if (type == DRIVE_REMOTE)   type_str = "NETWORK";
        else if (type == DRIVE_REMOVABLE) type_str = "REMOVABLE";

        w = snprintf(p, end - p,
            "%s type=%s total=%llu free=%llu|",
            root, type_str,
            (unsigned long long)total.QuadPart,
            (unsigned long long)free_total.QuadPart);
        if (w < 0 || p + w >= end) break;
        p += w;
    }

    return (int)(p - out);
}

// Права доступа к объекту (файл/папка) 
int sysinfo_get_perms(const char* path, char* out, size_t out_sz)
{
    PACL pDacl = NULL;
    PSECURITY_DESCRIPTOR pSD = NULL;
    DWORD res = GetNamedSecurityInfoA(
        path,
        SE_REGISTRY_KEY,
        DACL_SECURITY_INFORMATION,
        NULL,
        NULL,
        &pDacl,
        NULL,
        &pSD
    );

    if (res != ERROR_SUCCESS)
        return snprintf(out, out_sz, "ERR|GetNamedSecurityInfo: %lu", res);

    ACL_SIZE_INFORMATION aclInfo;
    if (!GetAclInformation(pDacl, &aclInfo, sizeof(aclInfo), AclSizeInformation))
    {
        LocalFree(pSD);
        return snprintf(out, out_sz, "ERR|GetAclInformation failed");
    }

    char* p = out;
    char* end = out + out_sz;

    int w = snprintf(p, end - p, "OK|");
    if (w < 0) { LocalFree(pSD); return w; }
    p += w;

    for (DWORD i = 0; i < aclInfo.AceCount; ++i)
    {
        LPVOID pAce = NULL;
        if (!GetAce(pDacl, i, &pAce))
            continue;

        BYTE aceType = ((PACE_HEADER)pAce)->AceType;
        const char* typeStr = (aceType == ACCESS_ALLOWED_ACE_TYPE) ? "ALLOW" :
            (aceType == ACCESS_DENIED_ACE_TYPE) ? "DENY" :
            "OTHER";

        ACCESS_ALLOWED_ACE* pAllowed = (ACCESS_ALLOWED_ACE*)pAce;
        PSID pSid = (PSID)&pAllowed->SidStart;

        char* sidStr = NULL;
        if (!ConvertSidToStringSidA(pSid, &sidStr))
            continue;

        CHAR name[128] = "";
        CHAR domain[128] = "";
        DWORD nameLen = sizeof(name);
        DWORD domLen = sizeof(domain);
        SID_NAME_USE use;
        if (!LookupAccountSidA(NULL, pSid, name, &nameLen, domain, &domLen, &use))
        {
            lstrcpyA(name, "UNKNOWN");
            lstrcpyA(domain, "");
        }

        DWORD mask = pAllowed->Mask;

        w = snprintf(p, end - p,
            "ACE%d type=%s sid=%s user=%s\\%s mask=0x%08lX|",
            (int)i,
            typeStr,
            sidStr,
            domain,
            name,
            mask);
        LocalFree(sidStr);

        if (w < 0 || p + w >= end) break;
        p += w;
    }

    LocalFree(pSD);
    return (int)(p - out);
}

// Владелец файла/папки
int sysinfo_get_owner(const char* path, char* out, size_t out_sz)
{
    PSID pOwnerSid = NULL;
    PSECURITY_DESCRIPTOR pSD = NULL;

    DWORD res = GetNamedSecurityInfoA(
        path,
        SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION,
        &pOwnerSid,
        NULL,
        NULL,
        NULL,
        &pSD
    );

    if (res != ERROR_SUCCESS)
        return snprintf(out, out_sz, "ERR|GetNamedSecurityInfo(owner): %lu", res);

    char* sidStr = NULL;
    if (!ConvertSidToStringSidA(pOwnerSid, &sidStr))
    {
        LocalFree(pSD);
        return snprintf(out, out_sz, "ERR|ConvertSidToStringSid failed");
    }

    CHAR name[128] = "";
    CHAR domain[128] = "";
    DWORD nameLen = sizeof(name);
    DWORD domLen = sizeof(domain);
    SID_NAME_USE use;
    if (!LookupAccountSidA(NULL, pOwnerSid, name, &nameLen, domain, &domLen, &use))
    {
        lstrcpyA(name, "UNKNOWN");
        lstrcpyA(domain, "");
    }

    int w = snprintf(out, out_sz,
        "OK|owner_sid=%s owner_name=%s\\%s",
        sidStr, domain, name);

    LocalFree(sidStr);
    LocalFree(pSD);
    return w;
}
