#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <iphlpapi.h>
#include <intrin.h>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>
#include <fstream>
#include <algorithm>
#include <cstring>
#include <wincrypt.h>


#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "advapi32.lib")



// ======================= ”“»À»“€ =======================
static inline uint32_t rotl32(uint32_t x, int r) { return (x << r) | (x >> (32 - r)); }
static inline uint8_t  rol8(uint8_t v, uint8_t r) { return (uint8_t)((v << r) | (v >> (8 - r))); }
static bool check_password_multi(const std::string& pwd);
static void pwdchk_end_marker();

static std::string decrypt_str(const uint8_t* enc, size_t n, uint8_t k) {
    std::string s; s.resize(n);
    for (size_t i = 0; i < n; i++) s[i] = char(rol8(enc[i] ^ k, (uint8_t)((i + k) & 7)));
    return s;
}

#undef ENC_STR_BYTES
#undef DEC_STR
#define ENC_STR_BYTES(name, key, ...) \
    static const uint8_t name##_data[] = { __VA_ARGS__ }; \
    static const size_t  name##_len  = sizeof(name##_data); \
    static const uint8_t name##_key  = key;

#define DEC_STR(name) decrypt_str(name##_data, name##_len, name##_key)

static uint32_t crc32_mem(const uint8_t* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int j = 0; j < 8; j++) c = (c >> 1) ^ (0xEDB88320u * (c & 1));
    }
    return ~c;
}

static bool read_all(const std::wstring& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f)return false;
    f.seekg(0, std::ios::end); size_t sz = (size_t)f.tellg(); f.seekg(0, std::ios::beg);
    out.resize(sz); if (sz > 0)f.read(&out[0], sz); return true;
}
static bool write_all(const std::wstring& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f)return false; f.write(data.data(), (std::streamsize)data.size()); return true;
}

extern const uint8_t  msg_hello_data[];       extern const size_t  msg_hello_len;       extern const uint8_t  msg_hello_key;
extern const uint8_t  msg_dbg_data[];         extern const size_t  msg_dbg_len;         extern const uint8_t  msg_dbg_key;
extern const uint8_t  msg_crc_data[];         extern const size_t  msg_crc_len;         extern const uint8_t  msg_crc_key;
extern const uint8_t  msg_ok_data[];          extern const size_t  msg_ok_len;          extern const uint8_t  msg_ok_key;
extern const uint8_t  msg_fail_data[];        extern const size_t  msg_fail_len;        extern const uint8_t  msg_fail_key;
extern const uint8_t  msg_input_missing_data[]; extern const size_t msg_input_missing_len; extern const uint8_t msg_input_missing_key;
extern const uint8_t  msg_letter_freq_data[]; extern const size_t  msg_letter_freq_len; extern const uint8_t  msg_letter_freq_key;
extern const uint8_t  msg_useful_done_data[]; extern const size_t  msg_useful_done_len; extern const uint8_t  msg_useful_done_key;

// ==================== ¿Õ“»-Œ“À¿ƒ ¿ ====================
static bool dbg_is_present_basic() {
    if (IsDebuggerPresent())return true;
    BOOL crdp = FALSE; CheckRemoteDebuggerPresent(GetCurrentProcess(), &crdp);
    return crdp == TRUE;
}
#if defined(_M_IX86)
static bool dbg_peb_being_debugged() { unsigned long peb = __readfsdword(0x30); if (!peb) return false; unsigned char* p = (unsigned char*)peb; return p[2] != 0; }
#elif defined(_M_X64)
static bool dbg_peb_being_debugged() { unsigned long long peb = __readgsqword(0x60); if (!peb) return false; unsigned char* p = (unsigned char*)peb; return p[2] != 0; }
#else
static bool dbg_peb_being_debugged() { return false; }
#endif

typedef LONG NTSTATUS;
typedef enum _PROCESSINFOCLASS { ProcessDebugPort = 7, ProcessDebugFlags = 0x1F } PROCESSINFOCLASS;
typedef NTSTATUS(WINAPI* NtQueryInformationProcess_t)(HANDLE, PROCESSINFOCLASS, PVOID, ULONG, PULONG);

static bool dbg_ntqip() {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"); if (!ntdll) return false;
    auto NtQ = (NtQueryInformationProcess_t)GetProcAddress(ntdll, "NtQueryInformationProcess");
    if (!NtQ) return false; ULONG dbgPort = 0, r = 0;
    if (NtQ(GetCurrentProcess(), ProcessDebugPort, &dbgPort, sizeof(dbgPort), &r) == 0 && dbgPort) return true;
    ULONG noDebug = 0;
    if (NtQ(GetCurrentProcess(), ProcessDebugFlags, &noDebug, sizeof(noDebug), &r) == 0 && noDebug == 0) return true;
    return false;
}
static bool dbg_outputdebug_trick() { DWORD t0 = GetTickCount(); OutputDebugStringA("probe"); DWORD dt = GetTickCount() - t0; return dt > 50; }
static bool dbg_timing_rdtsc() {
#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
    unsigned __int64 t0 = __rdtsc(); for (volatile int i = 0; i < 100000; i++); unsigned __int64 t1 = __rdtsc(); return (t1 - t0) > 5000000ULL;
#else
    return false;
#endif
}
static bool dbg_modules_known() {
    const wchar_t* suspects[] = { L"ollydbg.exe",L"x64dbg.exe",L"ida.exe",L"windbg.exe",L"cheatengine.exe" };
    wchar_t buf[MAX_PATH]; GetModuleFileNameW(NULL, buf, MAX_PATH);
    std::wstring exe = buf; std::transform(exe.begin(), exe.end(), exe.begin(), ::towlower);
    for (auto s : suspects) if (exe.find(s) != std::wstring::npos) return true; return false;
}
static bool any_debugger() { int h = 0; h += dbg_peb_being_debugged() ? 1 : 0; h += dbg_ntqip() ? 1 : 0; h += dbg_is_present_basic() ? 1 : 0; h += dbg_outputdebug_trick() ? 1 : 0; h += dbg_timing_rdtsc() ? 1 : 0; h += dbg_modules_known() ? 1 : 0; return h > 0; }

// ==================== VM DETECTION ====================
static bool vm_bios_strings() {
    HKEY h; bool vm = false;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", 0, KEY_READ, &h) == ERROR_SUCCESS) {
        wchar_t val[512]; DWORD t = 0, b = sizeof(val);
        if (RegQueryValueExW(h, L"SystemManufacturer", 0, &t, (LPBYTE)val, &b) == ERROR_SUCCESS) {
            std::wstring s(val); std::transform(s.begin(), s.end(), s.begin(), ::towlower);
            if (s.find(L"vmware") != std::wstring::npos || s.find(L"virtualbox") != std::wstring::npos || s.find(L"qemu") != std::wstring::npos || s.find(L"parallels") != std::wstring::npos) vm = true;
        }
        RegCloseKey(h);
    }
    return vm;
}
static bool vm_mac_vendors() {
    IP_ADAPTER_INFO ai[32]; ULONG sz = sizeof(ai);
    if (GetAdaptersInfo(ai, &sz) != NO_ERROR) return false;
    for (PIP_ADAPTER_INFO p = ai; p; p = p->Next) {
        uint8_t* m = p->Address; if (m) {
            uint32_t ou = (m[0] << 16) | (m[1] << 8) | m[2];
            if (ou == 0x000569 || ou == 0x000C29 || ou == 0x001C14 || ou == 0x005056 || ou == 0x080027) return true;
        }
    }
    return false;
}
static bool vm_cpu_hvbit() {
#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
    int cpu[4] = { 0 }; __cpuid(cpu, 1); return (cpu[2] & (1 << 31)) != 0;
#else
    return false;
#endif
}
static bool any_vm() { int h = 0; h += vm_bios_strings() ? 1 : 0; h += vm_mac_vendors() ? 1 : 0; h += vm_cpu_hvbit() ? 1 : 0; return h >= 3; }

// ==================== CRC ÒÂÍˆËË .text ====================
static bool code_md5_section(std::string& md5hex) {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, path, MAX_PATH)) return false;

    HANDLE hFile = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    HANDLE hMap = CreateFileMappingW(hFile, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!hMap) { CloseHandle(hFile); return false; }

    uint8_t* base = (uint8_t*)MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, 0);
    if (!base) { CloseHandle(hMap); CloseHandle(hFile); return false; }

    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) { UnmapViewOfFile(base); CloseHandle(hMap); CloseHandle(hFile); return false; }

    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) { UnmapViewOfFile(base); CloseHandle(hMap); CloseHandle(hFile); return false; }

    IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    const uint8_t* text_raw = nullptr;
    DWORD raw_size = 0;

    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        char name[9] = { 0 }; memcpy(name, sec[i].Name, 8);
        if (strncmp(name, ".text", 5) == 0) {
            if (sec[i].PointerToRawData == 0 || sec[i].SizeOfRawData == 0) break;
            text_raw = base + sec[i].PointerToRawData;
            raw_size = sec[i].SizeOfRawData;
            break;
        }
    }

    bool ok = false;
    if (text_raw && raw_size) {
        HCRYPTPROV hProv = 0; HCRYPTHASH hHash = 0;
        if (!CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
            CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT);
        }
        if (hProv && CryptCreateHash(hProv, CALG_MD5, 0, 0, &hHash)) {
            
            if (CryptHashData(hHash, text_raw, raw_size, 0)) {
                BYTE hv[16]; DWORD cb = sizeof(hv);
                if (CryptGetHashParam(hHash, HP_HASHVAL, hv, &cb, 0)) {
                    char hex[33] = { 0 };
                    for (DWORD i = 0; i < cb; ++i) sprintf_s(hex + i * 2, 3, "%02x", hv[i]);
                    md5hex.assign(hex, 32);
                    ok = true;
                }
            }
            CryptDestroyHash(hHash);
        }
        if (hProv) CryptReleaseContext(hProv, 0);
    }

    UnmapViewOfFile(base);
    CloseHandle(hMap);
    CloseHandle(hFile);
    return ok;
}


static bool code_crc32_section_by_name(const char* sec_name, uint32_t& out) {
    HMODULE h = GetModuleHandleW(NULL);
    if (!h) return false;

    auto base = (uint8_t*)h;
    auto dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;

    auto nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    auto sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        char n[9] = { 0 };
        memcpy(n, sec[i].Name, 8);
        if (std::string(n) == sec_name) {
            size_t sz = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
            out = crc32_mem(base + sec[i].VirtualAddress, sz);
            return true;
        }
    }
    return false;
}

static bool code_crc32_pwd_section(uint32_t& out) {
    auto start = reinterpret_cast<const uint8_t*>(
        reinterpret_cast<const void*>(&check_password_multi)
        );
    auto end = reinterpret_cast<const uint8_t*>(
        reinterpret_cast<const void*>(&pwdchk_end_marker)
        );

    if (!start || !end || end <= start) {
        puts("FAIL!");
        return false;
    }

    size_t sz = static_cast<size_t>(end - start);
    out = crc32_mem(start, sz);
    return true;
}


// ==================== œ–Œ¬≈– ¿ œ¿–ŒÀﬂ ====================
#pragma optimize("", off)
__declspec(noinline)
static bool check_password_multi(const std::string& pwd) {
    bool ok = (pwd == "starlight-2025");
    return ok;
}
__declspec(noinline)

static void pwdchk_end_marker() {
    
}

#pragma optimize("", on)


// ==================== —≈–»…Õ»  ====================
static std::string derive_serial(const std::string& pwd) {
    uint32_t c = 0; for (unsigned i = 0; i < pwd.size(); i++) c = rotl32(c ^ (uint8_t)pwd[i], (i % 5) + 1) + 0x9E3779B9u;
    c ^= crc32_mem((const uint8_t*)pwd.data(), pwd.size());
    static const char A[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    std::string tail(10, '0'); uint64_t x = ((uint64_t)c << 20) ^ 0xA5A5BEEFu;
    for (int i = 0; i < 10; i++) { tail[i] = A[(int)(x % 36)]; x = (x * 1103515245u + 12345u); }
    return "KEY$" + tail + "$";
}

// ==================== œŒÀ≈«Õ¿ﬂ ◊¿—“‹ ====================
static void useful_work() {
    std::string in;
    if (!read_all(L"input.txt", in)) { puts(DEC_STR(msg_input_missing).c_str()); return; }
    int f[26] = { 0 };
    for (unsigned char ch : in) { if (ch >= 'A' && ch <= 'Z') ch = ch - 'A' + 'a'; if (ch >= 'a' && ch <= 'z') f[ch - 'a']++; }
    std::string rep = DEC_STR(msg_letter_freq) + "\n";
    for (int i = 0; i < 26; i++) { char line[64]; sprintf_s(line, "  %c : %d\n", 'a' + i, f[i]); rep += line; }
    write_all(L"useful_output.txt", rep); puts(DEC_STR(msg_useful_done).c_str());
}

// ==================== «¿ÿ»‘–Œ¬¿ÕÕ€≈ —“–Œ » ====================
ENC_STR_BYTES(msg_hello, 0x5A,
    0x15, 0xFD, 0x89, 0x5B, 0x57, 0xBE, 0x3B, 0xEB, 0x80, 0xF3,
    0x0C, 0x5B, 0x6B, 0x98, 0x38, 0x4A, 0x15, 0xFD, 0x89, 0x0A
)
ENC_STR_BYTES(msg_dbg, 0x33,
    0x58, 0x21, 0xD9, 0xB3, 0xBB, 0x56, 0x02, 0x6E, 0xDF, 0x45, 0x18, 0xFA,
    0x6D, 0x65, 0x95, 0x3B, 0xBF, 0x65, 0x90, 0xA6, 0xF5, 0x47, 0x81, 0x2A,
    0xF6, 0x31, 0x19, 0xD2, 0xE1, 0x47, 0x87, 0xA8, 0xDF, 0xD1, 0x63
)
ENC_STR_BYTES(msg_crc, 0x21,
    0x8C, 0x69, 0x8A, 0x23, 0x3B, 0x9C, 0xE9, 0x44, 0x31, 0x7B, 0xEC, 0x66,
    0x0A, 0xBC, 0xC5, 0x48, 0x1B, 0x7F, 0x25, 0x47, 0x2A, 0x84, 0xF9, 0x44,
    0x13, 0xAA, 0x60
)
ENC_STR_BYTES(msg_ok, 0x42,
    0x94, 0x27, 0x97, 0x43, 0x0F, 0xA8, 0x21, 0xF3, 0x1B, 0x2C, 0x75, 0x33,
    0xC2, 0xE4, 0x27, 0x7B, 0x18, 0x6E, 0x84, 0x43, 0x9F, 0xA6, 0x2B, 0x78,
    0x5F, 0xEE, 0xA4, 0x43, 0x93, 0x9C, 0x62, 0xFB, 0x1B, 0x0C, 0xD4, 0x49,
    0xF3, 0x1E, 0x36, 0x7E, 0x5F, 0x03
)
ENC_STR_BYTES(msg_fail,0x2B,
    0x40,0xF9,0xC1,0xAB,0x85,0x59,0x9C,0xB0,0xC7,0x29,0xA8,0xAE,
    0xCD,0x58,0x90,0xF0,0x65,0x6D,0x5A,0xAB,0xA9,0x48,0x9A,0x72,
    0x45,0x1C,0x2A,0xBA,0xE1,0x45,0x9F,0x72,0xA7,0xC9,0x7B
)
ENC_STR_BYTES(msg_input_missing, 0x11,
    0xA5, 0x8A, 0x1F, 0x46, 0xB2, 0xA9, 0xF9, 0x69, 0x2B, 0x19, 0xDC, 0xE7,
    0xB2, 0x91, 0xDD, 0x7E, 0xAB, 0x8A, 0x9D, 0xA2, 0x10, 0xA8, 0xCF, 0x65,
    0x25, 0x4B, 0xDC, 0x67, 0x10, 0xC0, 0xCF, 0x31, 0x29, 0x8D, 0xFC, 0x27,
    0x3A, 0xDC, 0xF7, 0x3F, 0x14
)
ENC_STR_BYTES(msg_letter_freq, 0x12,
    0x01, 0xBE, 0x55, 0xB1, 0x87, 0xF6, 0x32, 0x21, 0x8E, 0xBE, 0x05, 0xB9,
    0x87, 0xCE, 0x71, 0xA6, 0x4B, 0x7C, 0x10, 0x53, 0x97, 0x4E, 0x3C, 0x2F,
    0x58, 0x55
)
ENC_STR_BYTES(msg_useful_done, 0x13,
    0xB9, 0x24, 0x38, 0x8A, 0xF9, 0x7F, 0x03, 0xCE, 0xFE, 0x34, 0x48, 0x93,
    0xD5, 0x7C, 0xA5, 0x0F, 0x9E, 0x45, 0xB0, 0x86, 0xDB, 0x3D, 0x03, 0xC7,
    0xBF, 0x45, 0x12, 0xC6, 0xF5, 0x76, 0x20, 0x4E, 0x9E, 0xE6, 0x68, 0xC6,
    0xFB, 0x63, 0xA9, 0x0E, 0xD6, 0x54, 0xD0, 0xC2, 0x07
)
// ==================== MAIN ====================
int main() {
    puts(DEC_STR(msg_hello).c_str());


   /* if (any_debugger() || any_vm()) {
        puts(DEC_STR(msg_dbg).c_str());
        return 1;
    }*/

    //std::string md5hex;
    //if (!code_md5_section(md5hex)) {
    //    puts("Failed to compute MD5 of .text section.");
    //    return 1;
    //}
    //char md5buf[80];
    //sprintf_s(md5buf, "MD5(.text)   = %s", md5hex.c_str());
    //puts(md5buf);


    //const char EXPECTED_MD5[] = "a8b87f6195bf6ab97b609144c123a2ca";
    //if (strcmp(md5hex.c_str(), EXPECTED_MD5) != 0) {
    //    puts("MD5 mismatch: integrity check failed.");
    //    return 1;
    //}


    uint32_t crc_pwd = 0;
    if (!code_crc32_pwd_section(crc_pwd)) {
        puts("Failed to compute CRC32 of password check code (.pwdchk).");
        return 1;
    }

  
    char crc_pwd_buf[64];
    sprintf_s(crc_pwd_buf, "CRC32(.pwdchk) = %08X", crc_pwd);
    puts(crc_pwd_buf);

    static const uint32_t EXPECTED_PWDCHK_CRC = 0xF2D85336;

    if (crc_pwd != EXPECTED_PWDCHK_CRC) {
        puts("Password check code integrity failed.");
        return 1;
    }



    
    std::string pwd;
    {
        char buf[1024];
        // ˜ËÚ‡ÂÏ ÒÚÓÍÛ Ò stdin
        if (!fgets(buf, sizeof(buf), stdin)) {
            puts("Failed to read password from console.");
            return 1;
        }
        // Û·Ë‡ÂÏ Á‡‚Â¯‡˛˘ËÂ \r/\n
        size_t len = strlen(buf);
        while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) { buf[--len] = '\0'; }
        pwd.assign(buf, len);
    }
    bool ok = check_password_multi(pwd);


    if (ok) { std::string s = derive_serial(pwd); write_all(L"serial.txt", s + "\n"); puts(DEC_STR(msg_ok).c_str()); useful_work(); return 0; }
    puts(DEC_STR(msg_fail).c_str()); return 2;
}
