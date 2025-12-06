#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <strsafe.h>
#include <vector>
#include <string>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <unordered_map>

#pragma comment(lib, "Advapi32.lib")
#pragma comment(lib, "Shlwapi.lib")
#pragma comment(lib, "Shell32.lib")

// -------------------- Конфиг --------------------
struct Config {
    std::wstring sourceDir;             // корень бэкапа
    std::wstring zipPath;               // итоговый ZIP
    std::vector<std::wstring> masks;    // маски (*.txt;*.docx;name.exe)
};

static std::wstring g_exeDir;
static std::wstring g_logPath;
static const std::wstring g_serviceName = L"BackupZipService";
static Config g_cfg;

static SERVICE_STATUS          g_svcStatus{};
static SERVICE_STATUS_HANDLE   g_svcHandle = nullptr;
static HANDLE                  g_stopEvent = nullptr;
static HANDLE                  g_worker = nullptr;
static HANDLE                  g_dirHandle = INVALID_HANDLE_VALUE;

// -------------------- Лог --------------------
static void Log(const wchar_t* fmt, ...)
{
    wchar_t line[1024];
    va_list ap; va_start(ap, fmt);
    StringCchVPrintfW(line, 1024, fmt, ap);
    va_end(ap);

    HANDLE h = CreateFileW(g_logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    SetFilePointer(h, 0, nullptr, FILE_END);

    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t ts[64];
    StringCchPrintfW(ts, 64, L"[%04u-%02u-%02u %02u:%02u:%02u] ",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    char buf[2048]; DWORD w;
    WideCharToMultiByte(CP_UTF8, 0, ts, -1, buf, sizeof(buf), nullptr, nullptr);
    WriteFile(h, buf, (DWORD)strlen(buf), &w, nullptr);
    WideCharToMultiByte(CP_UTF8, 0, line, -1, buf, sizeof(buf), nullptr, nullptr);
    WriteFile(h, buf, (DWORD)strlen(buf), &w, nullptr);
    WriteFile(h, "\r\n", 2, &w, nullptr);
    CloseHandle(h);
}

// -------------------- Конфиг-файл --------------------
static bool TrimInPlace(std::wstring& s) {
    auto notsp = [](wchar_t c) { return c != L' ' && c != L'\t' && c != L'\r' && c != L'\n'; };
    auto b = std::find_if(s.begin(), s.end(), notsp);
    auto e = std::find_if(s.rbegin(), s.rend(), notsp).base();
    if (b >= e) { s.clear(); return false; }
    s.assign(b, e);
    return true;
}

static bool LoadConfig(Config& out)
{
    std::wstring path = g_exeDir + L"\\config.txt";
    FILE* f = nullptr;
    _wfopen_s(&f, path.c_str(), L"rt, ccs=UTF-8");
    if (!f) { Log(L"Не найден config.txt (%s)", path.c_str()); return false; }

    wchar_t line[1024];
    std::wstring src, zip, masksRaw;
    while (fgetws(line, 1024, f)) {
        std::wstring l = line; TrimInPlace(l);
        if (l.empty() || l[0] == L'#') continue;
        size_t eq = l.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = l.substr(0, eq), val = l.substr(eq + 1);
        TrimInPlace(key); TrimInPlace(val);
        std::transform(key.begin(), key.end(), key.begin(), ::towlower);
        if (key == L"sourcedir") src = val;
        else if (key == L"zippath") zip = val;
        else if (key == L"masks") masksRaw = val;
    }
    fclose(f);

    if (src.empty() || zip.empty() || masksRaw.empty()) {
        Log(L"Неполный config.txt (нужны SourceDir, ZipPath, Masks)");
        return false;
    }

    out.sourceDir = src;
    out.zipPath = zip;
    out.masks.clear();
    size_t pos = 0;
    while (pos < masksRaw.size()) {
        size_t semi = masksRaw.find(L';', pos);
        if (semi == std::wstring::npos) semi = masksRaw.size();
        std::wstring m = masksRaw.substr(pos, semi - pos);
        TrimInPlace(m);
        if (!m.empty()) out.masks.push_back(m);
        pos = semi + 1;
    }
    return true;
}

// -------------------- Маски --------------------
static bool MatchAnyMask(const std::wstring& name, const std::vector<std::wstring>& masks)
{
    for (const auto& m : masks)
        if (PathMatchSpecW(name.c_str(), m.c_str())) return true;
    return false;
}

// -------------------- CRC32 --------------------
static uint32_t crc32_table[256];
static void crc32_init() {
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int j = 0; j < 8; ++j) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        crc32_table[i] = c;
    }
}
static uint32_t crc32_update(uint32_t crc, const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*)data; crc ^= 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) crc = crc32_table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

// -------------------- DOS-время для ZIP --------------------
static void FileTimeToDosDateTimeZip(const FILETIME& ft, WORD& dosDate, WORD& dosTime)
{
    FILETIME lft; FileTimeToLocalFileTime(&ft, &lft);
    SYSTEMTIME st; FileTimeToSystemTime(&lft, &st);
    dosDate = ((st.wYear - 1980) << 9) | (st.wMonth << 5) | st.wDay;
    dosTime = (st.wHour << 11) | (st.wMinute << 5) | (st.wSecond / 2);
}

// -------------------- Скан каталога (рекурсивно) --------------------
struct FileEntry {
    std::wstring rel;      // относительный путь (для ZIP)
    std::wstring full;     // полный путь (чтение файла)
    uint64_t     size;
    FILETIME     ftWrite;
};

static void ListFilesRecursive(const std::wstring& base, const std::wstring& sub,
    const std::vector<std::wstring>& masks, std::vector<FileEntry>& out)
{
    std::wstring dir = base;
    if (!sub.empty()) dir += L"\\" + sub;

    WIN32_FIND_DATAW ffd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &ffd);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        if (ffd.cFileName[0] == L'.') continue;
        std::wstring rel = sub.empty() ? ffd.cFileName : (sub + L"\\" + ffd.cFileName);
        std::wstring full = base + L"\\" + rel;

        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ListFilesRecursive(base, rel, masks, out);
        }
        else {
            if (!MatchAnyMask(ffd.cFileName, masks)) continue;
            ULARGE_INTEGER sz; sz.LowPart = ffd.nFileSizeLow; sz.HighPart = ffd.nFileSizeHigh;
            FileEntry fe{ rel, full, sz.QuadPart, ffd.ftLastWriteTime };
            out.push_back(std::move(fe));
        }
    } while (FindNextFileW(h, &ffd));
    FindClose(h);
}

// -------------------- ZIP структуры --------------------
#pragma pack(push,1)
struct LocalFileHeader {
    uint32_t sig;      // 0x04034b50
    uint16_t verNeed;  // 20
    uint16_t flags;    // 0
    uint16_t method;   // 0 (store)
    uint16_t time;     // dos
    uint16_t date;     // dos
    uint32_t crc32;
    uint32_t compSize;
    uint32_t uncompSize;
    uint16_t nameLen;
    uint16_t extraLen; // 0
};
struct CentralHeader {
    uint32_t sig;      // 0x02014b50
    uint16_t verMade;  // 20
    uint16_t verNeed;  // 20
    uint16_t flags;    // 0
    uint16_t method;   // 0
    uint16_t time;     // dos
    uint16_t date;     // dos
    uint32_t crc32;
    uint32_t compSize;
    uint32_t uncompSize;
    uint16_t nameLen;
    uint16_t extraLen;   // 0
    uint16_t commentLen; // 0
    uint16_t diskStart;  // 0
    uint16_t intAttr;    // 0
    uint32_t extAttr;    // 0
    uint32_t relOffset;  // смещение local header
};
struct EndOfCentral {
    uint32_t sig;      // 0x06054b50
    uint16_t diskNo;   // 0
    uint16_t cdDisk;   // 0
    uint16_t entriesDisk;
    uint16_t entries;
    uint32_t cdSize;
    uint32_t cdOffset;
    uint16_t commentLen; // 0
};
struct EOCDRaw {
    uint32_t sig;       // 0x06054b50
    uint16_t diskNo;
    uint16_t cdDisk;
    uint16_t entriesDisk;
    uint16_t entries;
    uint32_t cdSize;
    uint32_t cdOffset;
    uint16_t commentLen;
};
#pragma pack(pop)

// Поиск EOCD с конца буфера
static bool FindEOCD(const std::vector<uint8_t>& buf, size_t& eocdPos, EOCDRaw& eocdOut)
{
    if (buf.size() < 22) return false;
    const uint32_t SIG = 0x06054b50;
    size_t start = buf.size() > (22 + 1024 * 1024) ? buf.size() - (22 + 1024 * 1024) : 0;
    for (size_t i = buf.size() - 22; ; --i) {
        if (memcmp(&buf[i], &SIG, 4) == 0 && i + sizeof(EOCDRaw) <= buf.size()) {
            memcpy(&eocdOut, &buf[i], sizeof(EOCDRaw));
            if (eocdOut.sig == SIG) { eocdPos = i; return true; }
        }
        if (i == start) break;
    }
    return false;
}

static bool WriteAll(HANDLE h, const void* data, DWORD size)
{
    const BYTE* p = (const BYTE*)data; DWORD w;
    while (size) {
        if (!WriteFile(h, p, size, &w, nullptr)) return false;
        size -= w; p += w;
    }
    return true;
}

static bool FileToBuffer(const std::wstring& path, std::vector<uint8_t>& buf, uint32_t& outCrc)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; if (!GetFileSizeEx(f, &sz)) { CloseHandle(f); return false; }
    if (sz.QuadPart > 0xFFFFFFFFull) { CloseHandle(f); return false; } // упрощение
    buf.resize((size_t)sz.QuadPart);
    DWORD r = 0;
    if (!buf.empty() && !ReadFile(f, buf.data(), (DWORD)buf.size(), &r, nullptr)) { CloseHandle(f); return false; }
    CloseHandle(f);
    outCrc = crc32_update(0, buf.data(), buf.size());
    return true;
}

// заменяем в относительном имени обратные слэши на прямые для ZIP-совместимости
static std::string WidePathToZipNameA(const std::wstring& rel)
{
    std::wstring tmp = rel;
    std::replace(tmp.begin(), tmp.end(), L'\\', L'/');
    int len = WideCharToMultiByte(CP_UTF8, 0, tmp.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string utf8(len - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, tmp.c_str(), -1, utf8.data(), len, nullptr, nullptr);
    return utf8; // UTF-8 имя для ZIP
}


static bool BuildZipFromList(const std::wstring& zipPath, const std::vector<FileEntry>& files)
{
    // 1) читаем старый ZIP (если есть)
    std::vector<uint8_t> oldZip;
    EOCDRaw oldEOCD{}; size_t oldEOCDPos = 0;
    std::vector<uint8_t> oldCentralDir; // сырые байты старой CD
    uint16_t oldEntries = 0;

    if (HANDLE hOld = CreateFileW(zipPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        hOld != INVALID_HANDLE_VALUE)
    {
        LARGE_INTEGER sz{};
        if (GetFileSizeEx(hOld, &sz) && sz.QuadPart > 0 && sz.QuadPart <= (LONGLONG)(1024ull * 1024ull * 1024ull)) {
            oldZip.resize((size_t)sz.QuadPart);
            DWORD r = 0; ReadFile(hOld, oldZip.data(), (DWORD)oldZip.size(), &r, nullptr);
        }
        CloseHandle(hOld);

        if (!oldZip.empty() && FindEOCD(oldZip, oldEOCDPos, oldEOCD)) {
            size_t off = (size_t)oldEOCD.cdOffset;
            size_t len = (size_t)oldEOCD.cdSize;
            if (off + len <= oldZip.size()) {
                oldCentralDir.assign(oldZip.begin() + off, oldZip.begin() + off + len);
                oldEntries = oldEOCD.entries;
            }
        }
    }

    // --- НОВОЕ: индекс имеющихся записей по имени ---
    struct OldEntry {
        uint32_t size;
        uint16_t date, time;
    };
    std::unordered_map<std::string, OldEntry> oldIndex;

    {
        size_t i = 0;
        while (i + 46 <= oldCentralDir.size()) {
            // сигнатура Central Directory
            const uint32_t sig = *(const uint32_t*)&oldCentralDir[i];
            if (sig != 0x02014b50) break;

            const uint16_t nameLen = *(const uint16_t*)&oldCentralDir[i + 28];
            const uint16_t extraLen = *(const uint16_t*)&oldCentralDir[i + 30];
            const uint16_t commentLen = *(const uint16_t*)&oldCentralDir[i + 32];
            const uint32_t uncompSize = *(const uint32_t*)&oldCentralDir[i + 24];
            const uint16_t time = *(const uint16_t*)&oldCentralDir[i + 12];
            const uint16_t date = *(const uint16_t*)&oldCentralDir[i + 14];

            if (i + 46u + nameLen + extraLen + commentLen > oldCentralDir.size()) break;

            const char* namePtr = (const char*)&oldCentralDir[i + 46];
            std::string name(namePtr, namePtr + nameLen);

            oldIndex[name] = { uncompSize, date, time };

            i += 46u + nameLen + extraLen + commentLen;
        }
    }


    // 2) пишем во временный файл: сначала весь старый ZIP как есть
    std::wstring tmpPath = zipPath + L".tmp";
    HANDLE h = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) { Log(L"CreateFile(tmp) failed: %lu", GetLastError()); return false; }

    // если старого ZIP нет — префикс = 0; если есть — префикс = oldEOCD.cdOffset
    uint32_t prefixLen = 0;
    if (!oldZip.empty()) {
        prefixLen = oldCentralDir.empty() ? (uint32_t)oldZip.size() : (uint32_t)oldEOCD.cdOffset;
        if (prefixLen > oldZip.size()) prefixLen = (uint32_t)oldZip.size();
        DWORD w = 0; if (prefixLen) WriteFile(h, oldZip.data(), prefixLen, &w, nullptr);
        
    }
        // смещение для новых LocalFileHeader относительно начала файла = длина префикса
        uint32_t offset = prefixLen;

    // 3) дописываем НОВЫЕ файлы: Local + Data, собираем их Central-записи
    struct CRec { CentralHeader ch; std::string name; };
    std::vector<CRec> newCentral;

    for (const auto& fe : files) {
        // DOS-дата/время и имя для сравнения
        WORD d = 0, t = 0;
        FileTimeToDosDateTimeZip(fe.ftWrite, d, t);
        std::string nameA = WidePathToZipNameA(fe.rel); // UTF-8

        // если запись уже есть и не изменилась — пропускаем
        if (!oldIndex.empty()) {
            auto it = oldIndex.find(nameA);
            if (it != oldIndex.end()) {
                // сравниваем размер и DOS-время
                if (it->second.size == (uint32_t)fe.size && it->second.date == d && it->second.time == t) {
                    continue; // без изменений
                }
            }
        }

        // читаем содержимое ТОЛЬКО для изменившихся/новых
        std::vector<uint8_t> data; uint32_t crc = 0;
        if (!FileToBuffer(fe.full, data, crc)) continue;

        size_t nlen = nameA.size();

        LocalFileHeader lf{};
        lf.sig = 0x04034b50; lf.verNeed = 20; lf.flags = 0x0800; // UTF-8
        lf.method = 0; lf.time = t; lf.date = d; lf.crc32 = crc;
        lf.compSize = (uint32_t)data.size(); lf.uncompSize = (uint32_t)data.size();
        lf.nameLen = (uint16_t)nlen; lf.extraLen = 0;

        if (!WriteAll(h, &lf, sizeof(lf)) ||
            !WriteAll(h, nameA.data(), (DWORD)nlen) ||
            (!data.empty() && !WriteAll(h, data.data(), (DWORD)data.size())))
        {
            CloseHandle(h); DeleteFileW(tmpPath.c_str()); return false;
        }

        CentralHeader ch{};
        ch.sig = 0x02014b50; ch.verMade = 20; ch.verNeed = 20; ch.flags = 0x0800; // UTF-8
        ch.method = 0; ch.time = t; ch.date = d; ch.crc32 = crc;
        ch.compSize = (uint32_t)data.size(); ch.uncompSize = (uint32_t)data.size();
        ch.nameLen = (uint16_t)nlen; ch.extraLen = 0; ch.commentLen = 0;
        ch.diskStart = 0; ch.intAttr = 0; ch.extAttr = 0;
        ch.relOffset = offset;

        newCentral.push_back({ ch, nameA });
        offset += sizeof(LocalFileHeader) + (uint32_t)nlen + (uint32_t)data.size();
    }


    // 4) объединённая центральная директория: сначала СТАРАЯ CD (сырые байты), потом НОВЫЕ записи
    uint32_t cdStart = offset;

    if (!oldCentralDir.empty()) {
        if (!WriteAll(h, oldCentralDir.data(), (DWORD)oldCentralDir.size())) {
            CloseHandle(h); DeleteFileW(tmpPath.c_str()); return false;
        }
        offset += (uint32_t)oldCentralDir.size();
    }

    for (auto& rec : newCentral) {
        if (!WriteAll(h, &rec.ch, sizeof(rec.ch)) ||
            !WriteAll(h, rec.name.data(), (DWORD)rec.name.size()))
        {
            CloseHandle(h); DeleteFileW(tmpPath.c_str()); return false;
        }
        offset += sizeof(rec.ch) + (uint32_t)rec.name.size();
    }

    uint32_t cdSize = offset - cdStart;

    EndOfCentral eocd{};
    eocd.sig = 0x06054b50;
    eocd.diskNo = 0; eocd.cdDisk = 0;
    eocd.entriesDisk = (uint16_t)(oldEntries + (uint16_t)newCentral.size());
    eocd.entries = (uint16_t)(oldEntries + (uint16_t)newCentral.size());
    eocd.cdSize = cdSize;
    eocd.cdOffset = cdStart;
    eocd.commentLen = 0;

    if (!WriteAll(h, &eocd, sizeof(eocd))) { CloseHandle(h); DeleteFileW(tmpPath.c_str()); return false; }
    CloseHandle(h);

    // 5) создаём каталог назначения и подменяем файл
    if (size_t slash = zipPath.find_last_of(L"\\/"); slash != std::wstring::npos) {
        std::wstring dstDir = zipPath.substr(0, slash);
        SHCreateDirectoryExW(nullptr, dstDir.c_str(), nullptr);
    }
    if (!MoveFileExW(tmpPath.c_str(), zipPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        Log(L"MoveFileEx failed: %lu", GetLastError());
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    Log(L"ZIP обновлён: старые записи сохранены, новые добавлены (всего +%u)", (unsigned)newCentral.size());
    return true;
}



static bool CopyFileToBackup(const std::wstring& srcRoot, const std::wstring& dstRoot, const FileEntry& fe)
{
    // создаём целевой путь
    std::wstring relPath = fe.rel;
    std::wstring dstPath = dstRoot + L"\\" + relPath;

    // создаём подкаталоги, если их нет
    size_t slash = dstPath.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        std::wstring dir = dstPath.substr(0, slash);
        SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    }

    // если файл уже есть — не перезаписываем (чтобы старый бэкап остался)
    if (PathFileExistsW(dstPath.c_str())) {
        Log(L"Файл уже существует в бэкапе: %s", dstPath.c_str());
        return true;
    }

    // копируем файл
    if (!CopyFileW(fe.full.c_str(), dstPath.c_str(), TRUE)) {
        Log(L"Ошибка копирования %s -> %s (%lu)", fe.full.c_str(), dstPath.c_str(), GetLastError());
        return false;
    }

    Log(L"Скопирован файл: %s", dstPath.c_str());
    return true;
}

static bool RebuildBackup()
{
    std::vector<FileEntry> files;
    ListFilesRecursive(g_cfg.sourceDir, L"", g_cfg.masks, files);
    Log(L"Найдено %u файлов (для дозаписи в ZIP)", (unsigned)files.size());
    return BuildZipFromList(g_cfg.zipPath, files);
}



// -------------------- Watcher-поток --------------------
static DWORD WINAPI WatcherThread(LPVOID)
{
    RebuildBackup();
    DWORD lastBuild = GetTickCount();
    const DWORD cooldownMs = 1500; // не чаще 1.5с
    BYTE buffer[64 * 1024]; DWORD bytes = 0;
    
        while (WaitForSingleObject(g_stopEvent, 200) == WAIT_TIMEOUT) {
            if (g_dirHandle == INVALID_HANDLE_VALUE) break;
            if (ReadDirectoryChangesW(
            g_dirHandle, buffer, sizeof(buffer),
            TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
            FILE_NOTIFY_CHANGE_ATTRIBUTES | FILE_NOTIFY_CHANGE_SIZE |
            FILE_NOTIFY_CHANGE_LAST_WRITE,
            &bytes, nullptr, nullptr))
            {
                        // собрать пачку близких событий
                Sleep(400);
                DWORD now = GetTickCount();
                if (now - lastBuild >= cooldownMs) {
                    RebuildBackup();
                    lastBuild = now;
                
                }
            }
        
        }
   return 0;
}

// -------------------- Сервис --------------------
static void ReportStatus(DWORD state, DWORD winErr = NO_ERROR, DWORD waitHint = 0)
{
    g_svcStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_svcStatus.dwCurrentState = state;
    g_svcStatus.dwWin32ExitCode = winErr;
    g_svcStatus.dwWaitHint = waitHint;
    g_svcStatus.dwControlsAccepted = (state == SERVICE_START_PENDING) ? 0 : (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN);

    SetServiceStatus(g_svcHandle, &g_svcStatus);
}

static DWORD WINAPI HandlerEx(DWORD ctrl, DWORD, LPVOID, LPVOID)
{
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN) {
        Log(L"STOP/SHUTDOWN получен");
        ReportStatus(SERVICE_STOP_PENDING, NO_ERROR, 3000);
        if (g_stopEvent) SetEvent(g_stopEvent);
    }
    return NO_ERROR;
}

static void WINAPI ServiceMain(DWORD, LPWSTR*)
{
    g_svcHandle = RegisterServiceCtrlHandlerExW(g_serviceName.c_str(), HandlerEx, nullptr);
    if (!g_svcHandle) return;

    ReportStatus(SERVICE_START_PENDING, NO_ERROR, 3000);

    if (!LoadConfig(g_cfg)) { ReportStatus(SERVICE_STOPPED, ERROR_BAD_CONFIGURATION); return; }

    g_dirHandle = CreateFileW(g_cfg.sourceDir.c_str(), FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (g_dirHandle == INVALID_HANDLE_VALUE) {
        Log(L"Не удалось открыть директорию: %s (err=%lu)", g_cfg.sourceDir.c_str(), GetLastError());
        ReportStatus(SERVICE_STOPPED, GetLastError());
        return;
    }

    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_stopEvent) { ReportStatus(SERVICE_STOPPED, GetLastError()); return; }

    crc32_init();

    g_worker = CreateThread(nullptr, 0, WatcherThread, nullptr, 0, nullptr);
    if (!g_worker) { ReportStatus(SERVICE_STOPPED, GetLastError()); return; }

    ReportStatus(SERVICE_RUNNING);

    WaitForSingleObject(g_worker, INFINITE);

    if (g_dirHandle != INVALID_HANDLE_VALUE) { CloseHandle(g_dirHandle); g_dirHandle = INVALID_HANDLE_VALUE; }
    if (g_stopEvent) { CloseHandle(g_stopEvent); g_stopEvent = nullptr; }
    if (g_worker) { CloseHandle(g_worker); g_worker = nullptr; }

    ReportStatus(SERVICE_STOPPED);
}

// -------------------- SCP: install/remove/start/stop --------------------
static bool InstallService()
{
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE);
    if (!scm) { Log(L"OpenSCManager failed: %lu", GetLastError()); return false; }

    SC_HANDLE svc = CreateServiceW(
        scm, g_serviceName.c_str(), g_serviceName.c_str(),
        SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
        SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
        exe, nullptr, nullptr, nullptr, nullptr, nullptr);
    if (!svc) { Log(L"CreateService failed: %lu", GetLastError()); CloseServiceHandle(scm); return false; }

    CloseServiceHandle(svc); CloseServiceHandle(scm);
    Log(L"Сервис установлен");
    return true;
}

static bool RemoveService()
{
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!scm) { Log(L"OpenSCManager failed: %lu", GetLastError()); return false; }
    SC_HANDLE svc = OpenServiceW(scm, g_serviceName.c_str(), SERVICE_STOP | DELETE | SERVICE_QUERY_STATUS);
    if (!svc) { Log(L"OpenService failed: %lu", GetLastError()); CloseServiceHandle(scm); return false; }

    SERVICE_STATUS ss{};
    ControlService(svc, SERVICE_CONTROL_STOP, &ss);
    BOOL ok = DeleteService(svc);
    CloseServiceHandle(svc); CloseServiceHandle(scm);
    Log(ok ? L"Сервис удалён" : L"DeleteService failed");
    return !!ok;
}

static bool StartSvc()
{
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) { Log(L"OpenSCManager failed: %lu", GetLastError()); return false; }
    SC_HANDLE svc = OpenServiceW(scm, g_serviceName.c_str(), SERVICE_START);
    if (!svc) { Log(L"OpenService failed: %lu", GetLastError()); CloseServiceHandle(scm); return false; }
    BOOL ok = StartServiceW(svc, 0, nullptr);
    CloseServiceHandle(svc); CloseServiceHandle(scm);
    Log(ok ? L"Сервис запущен (запрос отправлен)" : L"StartService failed");
    return !!ok;
}

static bool StopSvc()
{
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) { Log(L"OpenSCManager failed: %lu", GetLastError()); return false; }
    SC_HANDLE svc = OpenServiceW(scm, g_serviceName.c_str(), SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (!svc) { Log(L"OpenService failed: %lu", GetLastError()); CloseServiceHandle(scm); return false; }
    SERVICE_STATUS ss{};
    BOOL ok = ControlService(svc, SERVICE_CONTROL_STOP, &ss);
    CloseServiceHandle(svc); CloseServiceHandle(scm);
    Log(ok ? L"Сервису отправлен STOP" : L"ControlService(STOP) failed");
    return !!ok;
}

// -------------------- Entry --------------------
int wmain(int argc, wchar_t* argv[])
{
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    wchar_t drive[_MAX_DRIVE], dir[_MAX_DIR];
    _wsplitpath_s(exe, drive, _countof(drive), dir, _countof(dir), nullptr, 0, nullptr, 0);
    wchar_t base[MAX_PATH]; _wmakepath_s(base, drive, dir, L"", L"");
    g_exeDir = base;
    g_logPath = g_exeDir + L"BackupService.log";

    if (argc > 1) {
        std::wstring cmd = argv[1];
        std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::towlower);
        if (cmd == L"install") return InstallService() ? 0 : 1;
        if (cmd == L"remove")  return RemoveService() ? 0 : 2;
        if (cmd == L"start")   return StartSvc() ? 0 : 3;
        if (cmd == L"stop")    return StopSvc() ? 0 : 4;
        wprintf(L"Usage: install | remove | start | stop\n");
        return 1;
    }

    // Запуск как служба
    SERVICE_TABLE_ENTRYW table[] = {
        { const_cast<LPWSTR>(g_serviceName.c_str()), (LPSERVICE_MAIN_FUNCTIONW)ServiceMain },
        { nullptr, nullptr }
    };
    if (!StartServiceCtrlDispatcherW(table)) {
        DWORD e = GetLastError();
        wprintf(L"StartServiceCtrlDispatcher failed (%lu). Run with: install | remove | start | stop\n", e);
        return (int)e;
    }
    return 0;
}
