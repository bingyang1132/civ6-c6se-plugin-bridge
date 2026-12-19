#ifndef CIV6_PLUGIN_GAMECORE
#define CIV6_PLUGIN_GAMECORE
#endif
#include "HookAPI.h"
#include "C6SEAbi.h"
#include <bcrypt.h>
#include <shlobj.h>
#include <share.h>
#include <stdarg.h>
#include <stdio.h>
#include <wctype.h>
#include <algorithm>
#include <string>
#include <vector>

#pragma comment(lib, "version.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace c6sebridge {

using namespace c6se;

static const char* const kPlugin  = "C6SEBridge";
static const char* const kVersion = "0.2.0";

static const char* const kCommunityExtensionId = "3351473b-0746-417a-a618-2b66a04d8f3d";
static const wchar_t* const kShellFile   = L"GameCore_XP2_Loader_FinalRelease.dll";
static const wchar_t* const kAddrLibFile = L"AddrLib.bin";

struct ExeHelperSet { uintptr_t rva[3]; uint32_t addrLibId[3]; };
static const ExeHelperSet kExeDx11 = { {0x100240, 0x1003d0, 0x1003f0}, {0xa50, 0xa51, 0xa52} };
static const ExeHelperSet kExeDx12 = { {0x100c00, 0x100d90, 0x100db0}, {0x807, 0x808, 0x809} };

static const char kPatGetConfiguration[] = "48 83 EC 38 48 8B 05 ?? ?? ?? ?? 48 85 C0 75 54";

static const char kPatModCount[] = "48 8B 89 88 00 00 00 48 8D 15 ?? ?? ?? ?? E9 ?? ?? ?? ??";

static const char kPatModName[] = "48 8B 89 88 00 00 00 4C 8D 0D ?? ?? ?? ?? 44 8B C2 48 8D 15 ?? ?? ?? ?? E9 ?? ?? ?? ??";

static const uintptr_t kRvaStartupGame    = 0x46be0;
static const uintptr_t kRvaPostInitialize = 0x463a0;
static const uint32_t  kIdStartupGame     = 0x531;
static const uint32_t  kIdPostInitialize  = 0x52a;

typedef void* (__fastcall* FnGetConfiguration)();
typedef int (__fastcall* FnModCount)(void* config);
typedef const char* (__fastcall* FnModName)(void* config, int index);
typedef void* (__cdecl* FnCreateGameContext)();
typedef void (__fastcall* FnStartupGame)(void* self);
typedef void (__fastcall* FnPostInitialize)(void* self, bool flag);
typedef void* (__cdecl* FnGetPlugin)(void* c6se);
typedef void (__cdecl* FnDestroyPlugin)(void* plugin);
typedef int (__fastcall* FnLoadOrder)(void* plugin);
typedef bool (__fastcall* FnNeverRemove)(void* plugin);
typedef void (__cdecl* FnAlignedFree)(void* p);

struct TestHooks {
    std::wstring exePath;
    std::string platform;
    std::string version;
    uint64_t versionPacked = 0;
    uint32_t exeKind = 0;
    std::vector<std::wstring> roots;
    std::wstring ownPath;
    std::wstring logPath;
};
static TestHooks* g_test = nullptr;

static HookAPI* g_api = nullptr;
static FILE* g_log = nullptr;

static std::string U8(const std::wstring& w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}
static std::wstring Wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

static void Log(const char* fmt, ...) {
    char line[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (g_log) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        fprintf(g_log, "[%02u:%02u:%02u.%03u] %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, line);
        fflush(g_log);
    }
    if (g_api && g_api->Log) g_api->Log("[%s] %s", kPlugin, line);
}

static std::wstring LogPath() {
    if (g_test) return g_test->logPath;
    PWSTR local = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) && local) dir = local;
    CoTaskMemFree(local);
    if (dir.empty()) return std::wstring();
    return dir + L"\\Firaxis Games\\Sid Meier's Civilization VI\\Logs\\C6SEBridge.log";
}

static void OpenLog() {
    if (g_log) return;
    const std::wstring path = LogPath();
    if (path.empty()) return;
    WIN32_FILE_ATTRIBUTE_DATA a{};
    const bool big = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) && (a.nFileSizeHigh || a.nFileSizeLow > 4u << 20);
    g_log = _wfsopen(path.c_str(), big ? L"wb" : L"ab", _SH_DENYWR);
}
static void CloseLog() {
    if (g_log) fclose(g_log);
    g_log = nullptr;
}

static bool IEq(const std::wstring& a, const wchar_t* b) { return _wcsicmp(a.c_str(), b) == 0; }
static std::wstring Parent(const std::wstring& p) {
    const size_t k = p.find_last_of(L"\\/");
    return k == std::wstring::npos ? std::wstring() : p.substr(0, k);
}
static std::wstring BaseName(const std::wstring& p) {
    const size_t k = p.find_last_of(L"\\/");
    return k == std::wstring::npos ? p : p.substr(k + 1);
}
static bool IsDir(const std::wstring& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static bool IsFile(const std::wstring& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static std::wstring FullPath(const std::wstring& p) {
    wchar_t buf[2048];
    const DWORD n = GetFullPathNameW(p.c_str(), 2048, buf, nullptr);
    std::wstring r = (n && n < 2048) ? std::wstring(buf, n) : p;
    while (r.size() > 3 && (r.back() == L'\\' || r.back() == L'/')) r.pop_back();
    return r;
}
static std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}
static bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out, size_t maxBytes) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart >= 0 && static_cast<uint64_t>(size.QuadPart) <= maxBytes;
    if (ok) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        ok = out.empty() || (ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size());
    }
    CloseHandle(h);
    if (!ok) out.clear();
    return ok;
}
static std::string Sha256Hex(const std::vector<uint8_t>& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    unsigned char digest[32];
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return "?";
    if (BCryptHash(alg, nullptr, 0, const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), digest, 32) == 0) {
        char b[3];
        for (unsigned char c : digest) { sprintf_s(b, "%02x", c); hex += b; }
    } else {
        hex = "?";
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return hex;
}

static bool MatchPattern(const void* at, const char* text) {
    const unsigned char* b = static_cast<const unsigned char*>(at);
    size_t i = 0;
    for (const char* p = text; *p;) {
        if (*p == ' ') { ++p; continue; }
        if (!p[1]) return false;
        if (p[0] != '?') {
            unsigned v = 0;
            if (sscanf_s(p, "%2x", &v) != 1) return false;
            if (b[i] != v) return false;
        }
        ++i;
        p += 2;
    }
    return i > 0;
}
static const unsigned char* RelTarget(const void* fn, size_t at, size_t next) {
    const unsigned char* b = static_cast<const unsigned char*>(fn);
    int32_t disp;
    memcpy(&disp, b + at, sizeof(disp));
    return b + next + disp;
}

static const IMAGE_NT_HEADERS64* NtHeaders(const uint8_t* base) {
    const IMAGE_DOS_HEADER* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x1000) return nullptr;
    const IMAGE_NT_HEADERS64* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return nullptr;
    return nt;
}
static size_t ImageSize(const void* base) {
    const IMAGE_NT_HEADERS64* nt = base ? NtHeaders(static_cast<const uint8_t*>(base)) : nullptr;
    return nt ? nt->OptionalHeader.SizeOfImage : 0;
}

static uint32_t ExportRva(const uint8_t* base, const char* name) {
    const IMAGE_NT_HEADERS64* nt = NtHeaders(base);
    if (!nt) return 0;
    const uint32_t size = nt->OptionalHeader.SizeOfImage;
    const IMAGE_DATA_DIRECTORY& d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!d.VirtualAddress || d.VirtualAddress + sizeof(IMAGE_EXPORT_DIRECTORY) > size) return 0;
    const IMAGE_EXPORT_DIRECTORY* e = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + d.VirtualAddress);
    if (e->AddressOfNames + 4ull * e->NumberOfNames > size || e->AddressOfNameOrdinals + 2ull * e->NumberOfNames > size ||
        e->AddressOfFunctions + 4ull * e->NumberOfFunctions > size)
        return 0;
    const uint32_t* names = reinterpret_cast<const uint32_t*>(base + e->AddressOfNames);
    const uint16_t* ords = reinterpret_cast<const uint16_t*>(base + e->AddressOfNameOrdinals);
    const uint32_t* funcs = reinterpret_cast<const uint32_t*>(base + e->AddressOfFunctions);
    const size_t want = strlen(name);
    for (uint32_t i = 0; i < e->NumberOfNames; ++i) {
        if (names[i] >= size || names[i] + want + 1 > size) continue;
        if (memcmp(base + names[i], name, want + 1) != 0) continue;
        if (ords[i] >= e->NumberOfFunctions) return 0;
        return funcs[ords[i]] < size ? funcs[ords[i]] : 0;
    }
    return 0;
}

static std::string ModuleTag(const void* addr) {
    HMODULE m = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(addr), &m) || !m) {
        char b[32];
        sprintf_s(b, "%p", addr);
        return b;
    }
    wchar_t path[1024];
    const DWORD n = GetModuleFileNameW(m, path, 1024);
    char b[64];
    sprintf_s(b, "+0x%llx", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(addr) - reinterpret_cast<uintptr_t>(m)));
    return U8(n ? BaseName(std::wstring(path, n)) : L"?") + b;
}

static DWORD SehFire(void (*fn)(void*, void*), void* ctx, void* payload) {
    __try { fn(ctx, payload); return 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
}
static DWORD SehGetPlugin(FnGetPlugin fn, void* c6, void** out) {
    __try { *out = fn(c6); return 0; } __except (EXCEPTION_EXECUTE_HANDLER) { *out = nullptr; return GetExceptionCode(); }
}
static DWORD SehDestroy(FnDestroyPlugin fn, void* plugin) {
    __try { fn(plugin); return 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
}
static DWORD SehLoadOrder(void* plugin, int* out) {
    __try {
        void* const* vt = *static_cast<void* const* const*>(plugin);
        *out = reinterpret_cast<FnLoadOrder>(vt[kSlotLoadOrder / sizeof(void*)])(plugin);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { *out = 0; return GetExceptionCode(); }
}
static DWORD SehNeverRemove(void* plugin, bool* out) {
    __try {
        void* const* vt = *static_cast<void* const* const*>(plugin);
        *out = reinterpret_cast<FnNeverRemove>(vt[kSlotNeverRemove / sizeof(void*)])(plugin);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { *out = true; return GetExceptionCode(); }
}
static const int kMaxMods = 1024;
static const int kModIdChars = 128;
static DWORD SehReadMods(FnGetConfiguration getCfg, FnModCount count, FnModName name, char (*out)[kModIdChars],
                         int* n, void** cfgOut) {
    __try {
        *n = 0;
        void* cfg = getCfg();
        *cfgOut = cfg;
        if (!cfg) return 0;
        int c = count(cfg);
        if (c < 0) c = 0;
        if (c > kMaxMods) c = kMaxMods;
        for (int i = 0; i < c; ++i) {
            const char* s = name(cfg, i);
            out[i][0] = 0;
            if (s) strncpy_s(out[i], kModIdChars, s, _TRUNCATE);
        }
        *n = c;
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
}
static DWORD SehCopy(void* dst, const void* src, size_t n) {
    __try { memcpy(dst, src, n); return 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
}

struct HostFacts {
    std::wstring exePath;
    uint32_t exeKind = 0;
    std::string platform;
    std::string version;
    uint64_t versionPacked = 0;
};

static bool DetectHostFacts(HostFacts& f, std::string& why) {
    if (g_test) {
        f.exePath = g_test->exePath;
        f.exeKind = g_test->exeKind;
        f.platform = g_test->platform;
        f.version = g_test->version;
        f.versionPacked = g_test->versionPacked;
        return true;
    }
    wchar_t buf[2048];
    const DWORD n = GetModuleFileNameW(nullptr, buf, 2048);
    if (!n || n >= 2048) { why = "exe path not available"; return false; }
    f.exePath.assign(buf, n);
    const std::wstring name = BaseName(f.exePath);
    if (IEq(name, L"CivilizationVI.exe")) f.exeKind = 0;
    else if (IEq(name, L"CivilizationVI_DX12.exe")) f.exeKind = 1;
    else { why = "exe is neither CivilizationVI.exe nor CivilizationVI_DX12.exe: " + U8(name); return false; }

    f.platform = IEq(BaseName(Parent(f.exePath)), L"Win64EOS") ? "Epic" : "Steam";
    DWORD dummy = 0;
    const DWORD vsize = GetFileVersionInfoSizeW(f.exePath.c_str(), &dummy);
    std::vector<uint8_t> vi(vsize ? vsize : 1);
    VS_FIXEDFILEINFO* ffi = nullptr;
    UINT len = 0;
    if (!vsize || !GetFileVersionInfoW(f.exePath.c_str(), 0, vsize, vi.data()) ||
        !VerQueryValueW(vi.data(), L"\\", reinterpret_cast<void**>(&ffi), &len) || !ffi || len < sizeof(*ffi)) {
        why = "exe file version not readable";
        return false;
    }
    char v[64];
    sprintf_s(v, "%u.%u.%u.%u", HIWORD(ffi->dwFileVersionMS), LOWORD(ffi->dwFileVersionMS), HIWORD(ffi->dwFileVersionLS),
              LOWORD(ffi->dwFileVersionLS));
    f.version = v;
    f.versionPacked = (static_cast<uint64_t>(ffi->dwFileVersionMS) << 32) | ffi->dwFileVersionLS;
    return true;
}

static std::vector<std::wstring> CollectRoots(const HostFacts& f) {
    if (g_test) return g_test->roots;
    std::vector<std::wstring> roots;
    const bool epic = f.platform == "Epic";
    if (!epic) {
        std::wstring up = f.exePath;
        for (int i = 0; i < 6; ++i) up = Parent(up);
        if (!up.empty()) roots.push_back(up + L"\\workshop\\content\\289070");
        wchar_t steam[1024];
        DWORD cb = sizeof(steam);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY,
                         nullptr, steam, &cb) == ERROR_SUCCESS)
            roots.push_back(std::wstring(steam) + L"\\steamapps\\workshop\\content\\289070");
    }
    std::wstring gameRoot = Parent(Parent(Parent(Parent(f.exePath))));
    if (!gameRoot.empty()) roots.push_back(gameRoot + L"\\DLC");
    PWSTR docs = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs)) && docs)
        roots.push_back(std::wstring(docs) + (epic ? L"\\My Games\\Sid Meier's Civilization VI (Epic)\\Mods"
                                                   : L"\\My Games\\Sid Meier's Civilization VI\\Mods"));
    CoTaskMemFree(docs);
    return roots;
}

struct ShellMod {
    std::wstring win64Dir;
    std::wstring modRoot;
    std::vector<std::string> modIds;
};

static std::vector<std::string> ModInfoIds(const std::wstring& modRoot) {
    std::vector<std::string> ids;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((modRoot + L"\\*.modinfo").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return ids;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(modRoot + L"\\" + fd.cFileName, bytes, 4u << 20)) continue;
        const std::string text(bytes.begin(), bytes.end());
        const size_t mod = text.find("<Mod ");
        if (mod == std::string::npos) continue;
        const size_t close = text.find('>', mod);
        size_t id = text.find("id=", mod);
        if (id == std::string::npos || (close != std::string::npos && id > close) || id + 4 >= text.size()) continue;
        const char q = text[id + 3];
        if (q != '"' && q != '\'') continue;
        const size_t end = text.find(q, id + 4);
        if (end == std::string::npos || end - (id + 4) > 64) continue;
        ids.push_back(text.substr(id + 4, end - (id + 4)));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return ids;
}

static void ListDlls(const std::wstring& dir, std::vector<std::wstring>& out) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const size_t n = wcslen(fd.cFileName);
        if (n < 5 || _wcsicmp(fd.cFileName + n - 4, L".dll") != 0) continue;
        out.push_back(dir + L"\\" + fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void Walk(const std::wstring& dir, std::vector<std::wstring>& dlls, std::vector<ShellMod>& shells, int depth) {
    if (depth > 24) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        const std::wstring full = dir + L"\\" + fd.cFileName;
        if (!_wcsicmp(fd.cFileName, L"c6se")) ListDlls(full, dlls);
        if (!_wcsicmp(fd.cFileName, L"Win64") && IEq(BaseName(dir), L"Binaries") &&
            IsFile(full + L"\\" + kShellFile) && IsFile(full + L"\\" + kAddrLibFile)) {
            ShellMod m;
            m.win64Dir = full;
            m.modRoot = Parent(dir);
            m.modIds = ModInfoIds(m.modRoot);
            shells.push_back(m);
        }
        Walk(full, dlls, shells, depth + 1);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

struct AddrLib {
    std::vector<uint8_t> data;

    bool FindChild(uint64_t dirOff, const char* name, uint64_t* child) const {
        const size_t want = strlen(name);
        for (uint64_t off = dirOff;; off += sizeof(AddrLibRec)) {
            if (off + sizeof(AddrLibRec) > data.size()) return false;
            AddrLibRec r;
            memcpy(&r, data.data() + off, sizeof(r));
            if (!r.name[0]) return false;
            if (strnlen(r.name, 16) == want && !memcmp(r.name, name, want)) { *child = r.off; return true; }
        }
    }
    uint64_t OsDirOffset() const {
        uint64_t v = 0;
        if (data.size() >= 16) memcpy(&v, data.data() + 8, 8);
        return v;
    }
    bool Valid() const {
        uint32_t magic = 0;
        if (data.size() < 0x28) return false;
        memcpy(&magic, data.data(), 4);
        return magic == 0x721 && OsDirOffset() >= 0x28 && OsDirOffset() < data.size();
    }

    uint64_t Lookup(const char* os, const char* platform, const char* version, const char* module, uint32_t id,
                    std::string* why) const {
        uint64_t o = OsDirOffset(), p = 0, v = 0, m = 0;
        if (!FindChild(o, os, &p)) { if (why) *why = std::string("OS not found: ") + os; return 0; }
        if (!FindChild(p, platform, &v)) { if (why) *why = std::string("platform not found: ") + platform; return 0; }
        if (!FindChild(v, version, &m)) { if (why) *why = std::string("version not found: ") + version; return 0; }
        uint64_t arr = 0;
        if (!FindChild(m, module, &arr)) { if (why) *why = std::string("module not found: ") + module; return 0; }
        const uint64_t at = arr + 8ull * id;
        if (at + 8 > data.size()) { if (why) *why = "id beyond the file"; return 0; }
        uint64_t rva = 0;
        memcpy(&rva, data.data() + at, 8);
        if (!rva && why) *why = "id has no address";
        return rva;
    }
    std::vector<AddrLibRec> OsRecords() const {

        std::vector<AddrLibRec> out;
        uint64_t limit = data.size();
        for (uint64_t off = OsDirOffset(); off + sizeof(AddrLibRec) <= limit && out.size() < 64; off += sizeof(AddrLibRec)) {
            AddrLibRec r;
            memcpy(&r, data.data() + off, sizeof(r));
            if (!r.name[0]) break;
            out.push_back(r);
            if (r.off > off && r.off < limit) limit = r.off;
        }
        return out;
    }
};

struct Plugin {
    std::wstring path;
    HMODULE module = nullptr;
    void* object = nullptr;
    FnDestroyPlugin destroy = nullptr;
    int loadOrder = 0;
    std::string name;
    std::string modId;
};

struct Overlap {
    uintptr_t addr = 0;
    std::vector<uint8_t> before;
    std::vector<uint8_t> pristine;
};
struct Section { uintptr_t addr; size_t size; std::vector<uint8_t> s0; };

struct State {
    bool hosting = false;
    bool loadAttempted = false;
    bool pluginsLoaded = false;
    bool fired5 = false, fired7 = false;
    HostFacts facts;
    HookImageId exeImage = kHookImageInvalid;
    uintptr_t exeBase = 0;
    size_t exeSize = 0;
    uintptr_t gameCoreBase = 0;
    size_t gameCoreSize = 0;
    std::wstring addrLibPath;
    std::wstring ownPath;
    std::vector<std::string> activeMods;
    std::vector<std::wstring> candidates;
    std::vector<Plugin> plugins;
    std::vector<Section> snapshot;
    std::vector<std::pair<uintptr_t, uintptr_t>> knownRuns;
    std::vector<Overlap> overlaps;
    FnGetConfiguration getCfg = nullptr;
    FnModCount modCount = nullptr;
    FnModName modName = nullptr;
};
static State* g_state = nullptr;

static FnCreateGameContext g_origCreate = nullptr;
static FnStartupGame g_origStartup = nullptr;
static FnPostInitialize g_origPostInit = nullptr;

alignas(16) static C6SEObject g_c6se;
static std::wstring g_strAddrLibPath, g_strExePath, g_strPlatformW;
static std::string g_strPlatform, g_strVersion;
static std::vector<AddrLibRec> g_osRecords;

static void* __fastcall VDtor(void* self, unsigned) { return self; }
static void* __fastcall VModuleInfo(C6SEObject* self) { return &self->moduleInfo; }
static void* __fastcall VEnvironment(C6SEObject* self) { return &self->env; }
static void* __fastcall VNull(C6SEObject*) { return nullptr; }
static void* __fastcall VBus(C6SEObject* self) { return &self->bus; }
static void* const g_c6seVtbl[5] = {
    reinterpret_cast<void*>(&VDtor), reinterpret_cast<void*>(&VModuleInfo), reinterpret_cast<void*>(&VEnvironment),
    reinterpret_cast<void*>(&VNull), reinterpret_cast<void*>(&VBus)};

static void SetW(RawWStr& s, const std::wstring& storage) {
    memset(&s, 0, sizeof(s));
    s.size = storage.size();
    if (storage.size() < 8) { wmemcpy(s.u.buf, storage.c_str(), storage.size()); s.cap = 7; }
    else { s.u.ptr = storage.c_str(); s.cap = storage.size(); }
}
static void SetA(RawStr& s, const std::string& storage) {
    memset(&s, 0, sizeof(s));
    s.size = storage.size();
    if (storage.size() < 16) { memcpy(s.u.buf, storage.c_str(), storage.size()); s.cap = 15; }
    else { s.u.ptr = storage.c_str(); s.cap = storage.size(); }
}

static void BuildMainObject(const State& st, const AddrLib& lib) {
    memset(&g_c6se, 0, sizeof(g_c6se));
    g_c6se.vtbl = g_c6seVtbl;
    g_strAddrLibPath = st.addrLibPath;
    g_strPlatform = st.facts.platform;
    g_strPlatformW = Wide(st.facts.platform);
    g_strVersion = st.facts.version;
    g_strExePath = st.facts.exePath;
    g_osRecords = lib.OsRecords();
    static const std::string kOs = "Windows";
    static const std::wstring kOsW = L"Windows";
    static const std::wstring kEmpty;
    Environment& env = g_c6se.env;
    SetW(env.addrLibPath, g_strAddrLibPath);
    SetA(env.os, kOs);
    SetA(env.platform, g_strPlatform);
    SetA(env.version, g_strVersion);
    memcpy(env.header, lib.data.data(), sizeof(env.header));
    env.osDir.begin = g_osRecords.data();
    env.osDir.end = g_osRecords.data() + g_osRecords.size();
    env.osDir.cap = env.osDir.end;
    ModuleInfo& mi = g_c6se.moduleInfo;
    SetW(mi.os, kOsW);
    SetW(mi.platform, g_strPlatformW);
    SetW(mi.exePath, g_strExePath);
    SetW(mi.unused60, kEmpty);
    mi.exeVersion = st.facts.versionPacked;
    mi.exeBase = st.exeBase;
    mi.exeKind = st.facts.exeKind;
    mi.gameCoreBase = st.gameCoreBase;
    mi.gameCoreKind = 2;
    g_c6se.bus.tag = 1;
}

static bool InModule(const void* p, const void* base, size_t size) {
    const uintptr_t a = reinterpret_cast<uintptr_t>(p), b = reinterpret_cast<uintptr_t>(base);
    return size && a >= b && a < b + size;
}

static int PurgeModuleFromBus(HMODULE m) {
    const size_t size = ImageSize(m);
    int removed = 0;
    for (int e = 0; e < kEventCount; ++e) {
        RawVec<BusElem>& v = g_c6se.bus.events[e];
        if (!v.begin) continue;
        BusElem* w = v.begin;
        for (BusElem* r = v.begin; r != v.end; ++r) {
            if (InModule(reinterpret_cast<const void*>(r->fn), m, size)) { ++removed; continue; }
            if (w != r) *w = *r;
            ++w;
        }
        v.end = w;
    }
    return removed;
}

static void FreeBusStorage() {
    HMODULE ucrt = GetModuleHandleW(L"ucrtbase.dll");
    FnAlignedFree alignedFree = ucrt ? reinterpret_cast<FnAlignedFree>(GetProcAddress(ucrt, "_aligned_free")) : nullptr;
    int freed = 0, leaked = 0;
    for (int e = 0; e < kEventCount; ++e) {
        RawVec<BusElem>& v = g_c6se.bus.events[e];
        if (v.begin) {
            void* raw = v.begin;
            const size_t bytes = reinterpret_cast<uintptr_t>(v.cap) - reinterpret_cast<uintptr_t>(v.begin);
            bool ok = alignedFree != nullptr;
            if (ok && bytes >= 0x1000) {
                void* back = nullptr;
                memcpy(&back, reinterpret_cast<uint8_t*>(v.begin) - 8, sizeof(back));
                const uintptr_t gap = reinterpret_cast<uintptr_t>(v.begin) - 8 - reinterpret_cast<uintptr_t>(back);
                ok = back && reinterpret_cast<uintptr_t>(back) < reinterpret_cast<uintptr_t>(v.begin) && gap <= 0x1f;
                raw = back;
            }
            if (ok) { alignedFree(raw); ++freed; } else { ++leaked; }
        }
        v.begin = v.end = v.cap = nullptr;
    }
    if (freed || leaked) Log("event bus storage: %d vector(s) freed, %d not freed (no UCRT _aligned_free, or an unexpected block)", freed, leaked);
}

static void Fire(int e, void* payload) {
    RawVec<BusElem>& v = g_c6se.bus.events[e];
    const size_t n = v.begin ? static_cast<size_t>(v.end - v.begin) : 0;
    Log("event %d: %zu callback(s)", e, n);
    if (!n) return;
    const std::vector<BusElem> elems(v.begin, v.end);
    for (size_t i = 0; i < elems.size(); ++i) {
        const BusElem& el = elems[i];
        const DWORD code = SehFire(el.fn, el.ctx, payload);
        if (code) Log("  event %d #%zu %s priority %d: FAULT 0x%08lx - caught, continuing with the next callback", e, i,
                      ModuleTag(reinterpret_cast<const void*>(el.fn)).c_str(), el.priority, code);
        else Log("  event %d #%zu %s priority %d: ok", e, i, ModuleTag(reinterpret_cast<const void*>(el.fn)).c_str(), el.priority);
    }
}

struct PristineReader {
    HANDLE file = INVALID_HANDLE_VALUE;
    std::vector<IMAGE_SECTION_HEADER> sections;
    std::vector<uint8_t> relocs;
    uint64_t prefBase = 0;
    int64_t delta = 0;
    bool ok = false;

    bool ReadAt(uint64_t off, void* out, size_t n) {
        LARGE_INTEGER li;
        li.QuadPart = static_cast<LONGLONG>(off);
        DWORD got = 0;
        return SetFilePointerEx(file, li, nullptr, FILE_BEGIN) && ReadFile(file, out, static_cast<DWORD>(n), &got, nullptr) && got == n;
    }
    bool RvaToFile(uint32_t rva, uint32_t n, uint64_t* off) const {
        for (const auto& s : sections)
            if (rva >= s.VirtualAddress && rva + n <= s.VirtualAddress + s.SizeOfRawData) {
                *off = s.PointerToRawData + (rva - s.VirtualAddress);
                return true;
            }
        return false;
    }
    bool Open(uintptr_t base) {
        wchar_t path[2048];
        const DWORD n = GetModuleFileNameW(reinterpret_cast<HMODULE>(base), path, 2048);
        if (!n || n >= 2048) return false;
        file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        IMAGE_DOS_HEADER dos;
        IMAGE_NT_HEADERS64 nt;
        if (!ReadAt(0, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE || !ReadAt(static_cast<uint64_t>(dos.e_lfanew), &nt, sizeof(nt)) ||
            nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
            return false;
        prefBase = nt.OptionalHeader.ImageBase;
        delta = static_cast<int64_t>(base - prefBase);
        sections.resize(nt.FileHeader.NumberOfSections);
        const uint64_t secOff = static_cast<uint64_t>(dos.e_lfanew) + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
        if (sections.empty() || !ReadAt(secOff, sections.data(), sections.size() * sizeof(IMAGE_SECTION_HEADER))) return false;
        const IMAGE_DATA_DIRECTORY& rd = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
        if (rd.VirtualAddress && rd.Size) {
            uint64_t off = 0;
            if (!RvaToFile(rd.VirtualAddress, rd.Size, &off)) return false;
            relocs.resize(rd.Size);
            if (!ReadAt(off, relocs.data(), relocs.size())) return false;
        }
        ok = true;
        return true;
    }

    bool Read(uint32_t rva, uint32_t n, uint8_t* out) {
        uint64_t off = 0;
        if (!ok || !RvaToFile(rva, n, &off) || !ReadAt(off, out, n)) return false;
        if (!delta) return true;
        for (size_t p = 0; p + 8 <= relocs.size();) {
            IMAGE_BASE_RELOCATION blk;
            memcpy(&blk, relocs.data() + p, sizeof(blk));
            if (blk.SizeOfBlock < 8 || p + blk.SizeOfBlock > relocs.size()) break;
            if (blk.VirtualAddress + 0x1000 + 8 > rva && blk.VirtualAddress < rva + n) {
                for (size_t k = 8; k + 2 <= blk.SizeOfBlock; k += 2) {
                    uint16_t ent;
                    memcpy(&ent, relocs.data() + p + k, 2);
                    if ((ent >> 12) != IMAGE_REL_BASED_DIR64) continue;
                    const uint32_t r = blk.VirtualAddress + (ent & 0xfff);
                    if (r + 8 <= rva || r >= rva + n) continue;
                    uint64_t fo = 0, val = 0;
                    if (!RvaToFile(r, 8, &fo) || !ReadAt(fo, &val, 8)) return false;
                    val += static_cast<uint64_t>(delta);
                    const uint8_t* vb = reinterpret_cast<const uint8_t*>(&val);
                    for (uint32_t j = 0; j < 8; ++j)
                        if (r + j >= rva && r + j < rva + n) out[r + j - rva] = vb[j];
                }
            }
            p += blk.SizeOfBlock;
        }
        return true;
    }
    ~PristineReader() { if (file != INVALID_HANDLE_VALUE) CloseHandle(file); }
};

static const size_t kOverlapMargin = 64;

static void TakeSnapshot() {
    State& st = *g_state;
    st.snapshot.clear();
    st.knownRuns.clear();
    const IMAGE_NT_HEADERS64* nt = NtHeaders(reinterpret_cast<const uint8_t*>(st.gameCoreBase));
    if (!nt) { Log("code snapshot: GameCore headers unreadable - overlap repair off"); return; }
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    size_t total = 0;
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (!(sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        Section s;
        s.addr = st.gameCoreBase + sec[i].VirtualAddress;
        s.size = sec[i].Misc.VirtualSize;
        s.s0.resize(s.size);
        if (SehCopy(s.s0.data(), reinterpret_cast<const void*>(s.addr), s.size)) { Log("code snapshot: section %u unreadable", i); continue; }
        total += s.size;
        st.snapshot.push_back(std::move(s));
    }
    Log("code snapshot: %zu executable byte(s) of the GameCore recorded before the c6se plugins run", total);
}

static void DiffSnapshot(int afterEvent) {
    State& st = *g_state;
    if (st.snapshot.empty()) return;
    std::vector<std::pair<uintptr_t, uintptr_t>> runs;
    for (const Section& s : st.snapshot) {
        const uint8_t* cur = reinterpret_cast<const uint8_t*>(s.addr);
        size_t i = 0;
        while (i < s.size) {
            const size_t blk = std::min<size_t>(4096, s.size - i);
            if (!memcmp(cur + i, s.s0.data() + i, blk)) { i += blk; continue; }
            const size_t end = i + blk;
            for (; i < end; ++i) {
                if (cur[i] == s.s0[i]) continue;
                size_t j = i;
                while (j < s.size && (cur[j] != s.s0[j] || (j + 8 < s.size && memcmp(cur + j, s.s0.data() + j, 8)))) ++j;
                if (!runs.empty() && s.addr + i - runs.back().second < 8) runs.back().second = s.addr + j;
                else runs.push_back({s.addr + i, s.addr + j});
                i = j;
            }
        }
    }
    PristineReader pr;
    bool prOpened = false;
    int fresh = 0;
    for (const auto& r : runs) {
        bool known = false;
        for (const auto& k : st.knownRuns) known = known || (r.first >= k.first && r.second <= k.second);
        if (known) continue;
        st.knownRuns.push_back(r);
        ++fresh;
        const Section* sec = nullptr;
        for (const Section& s : st.snapshot) if (r.first >= s.addr && r.second <= s.addr + s.size) sec = &s;
        if (!sec) continue;

        const uintptr_t wlo = std::max<uintptr_t>(sec->addr, r.first - kOverlapMargin);
        const uintptr_t whi = std::min<uintptr_t>(sec->addr + sec->size, r.second + kOverlapMargin);
        std::vector<uint8_t> file(whi - wlo);
        if (!prOpened) { prOpened = true; pr.Open(st.gameCoreBase); }
        const bool havePristine = pr.ok && pr.Read(static_cast<uint32_t>(wlo - st.gameCoreBase), static_cast<uint32_t>(whi - wlo), file.data());
        auto differs = [&](uintptr_t a) { return sec->s0[a - sec->addr] != file[a - wlo]; };
        uintptr_t lo = r.first, hi = r.second;
        bool overlap = false;
        if (havePristine) {
            for (uintptr_t a = r.first; a < r.second; ++a) overlap = overlap || differs(a);
            for (bool grew = true; grew;) {
                grew = false;
                for (uintptr_t k = 1; k <= 4 && lo - k >= wlo; ++k)
                    if (differs(lo - k)) { lo -= k; grew = overlap = true; break; }
            }
            for (bool grew = true; grew;) {
                grew = false;
                for (uintptr_t k = 0; k < 4 && hi + k < whi; ++k)
                    if (differs(hi + k)) { hi += k + 1; grew = overlap = true; break; }
            }
        }
        Overlap ov;
        ov.addr = lo;
        ov.before.assign(sec->s0.data() + (lo - sec->addr), sec->s0.data() + (hi - sec->addr));
        if (havePristine) ov.pristine.assign(file.data() + (lo - wlo), file.data() + (hi - wlo));
        Log("  after event %d: c6se code change at GameCore+0x%llx (%llu byte(s))%s", afterEvent,
            static_cast<unsigned long long>(r.first - st.gameCoreBase), static_cast<unsigned long long>(r.second - r.first),
            !havePristine ? " - file bytes unavailable, not checked" :
            overlap ? " - OVERLAP: the code there had already been changed before the c6se plugins ran (a Civ6DllLoader "
                      "hook or patch); the c6se hook sits on top of it; after event 8 the file's original bytes are "
                      "written back if the plugin restored the older, already released hook" : "");
        if (overlap) st.overlaps.push_back(std::move(ov));
    }
    if (fresh) Log("after event %d: %d new c6se code change(s), %zu overlap(s) so far", afterEvent, fresh, st.overlaps.size());
}

static void ReleaseSnapshot() {
    if (!g_state->snapshot.empty()) Log("code snapshot released");
    g_state->snapshot.clear();
    g_state->snapshot.shrink_to_fit();
}

static void RepairOverlaps() {
    State& st = *g_state;
    for (const Overlap& ov : st.overlaps) {
        const size_t n = ov.before.size();
        std::vector<uint8_t> cur(n);
        if (SehCopy(cur.data(), reinterpret_cast<const void*>(ov.addr), n)) { Log("overlap GameCore+0x%llx: unreadable", static_cast<unsigned long long>(ov.addr - st.gameCoreBase)); continue; }
        bool fits = true, needed = false;
        for (size_t i = 0; i < n; ++i) {
            fits = fits && (cur[i] == ov.before[i] || cur[i] == ov.pristine[i]);
            needed = needed || cur[i] != ov.pristine[i];
        }
        const unsigned long long rva = ov.addr - st.gameCoreBase;
        if (!needed) { Log("overlap GameCore+0x%llx: already original, nothing to do", rva); continue; }
        if (!fits) { Log("overlap GameCore+0x%llx: bytes are neither the pre-plugin nor the original ones - left as they are", rva); continue; }
        DWORD old = 0;
        if (!VirtualProtect(reinterpret_cast<void*>(ov.addr), n, PAGE_EXECUTE_READWRITE, &old)) { Log("overlap GameCore+0x%llx: VirtualProtect failed", rva); continue; }
        memcpy(reinterpret_cast<void*>(ov.addr), ov.pristine.data(), n);
        DWORD tmp = 0;
        VirtualProtect(reinterpret_cast<void*>(ov.addr), n, old, &tmp);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(ov.addr), n);
        Log("overlap GameCore+0x%llx: the c6se plugin restored the old (already disabled) hook bytes; original %zu byte(s) written back", rva, n);
    }
    st.overlaps.clear();
}

static bool SamePath(const std::wstring& a, const std::wstring& b) { return Lower(FullPath(a)) == Lower(FullPath(b)); }

static std::string Printable(const char* s, size_t cap) {
    const size_t n = strnlen(s, cap);
    if (n == 0 || n == cap) return std::string();
    for (size_t i = 0; i < n; ++i) if (static_cast<unsigned char>(s[i]) < 0x20 || static_cast<unsigned char>(s[i]) > 0x7e) return std::string();
    return std::string(s, n);
}

static bool IsActive(const std::string& id) {
    for (const auto& m : g_state->activeMods) if (!_stricmp(m.c_str(), id.c_str())) return true;
    return false;
}

static std::vector<std::string> OwnerModIds(const std::wstring& dll, std::string& why) {
    const std::wstring c6seDir = Parent(dll), win64 = Parent(c6seDir), binaries = Parent(win64);
    if (!IEq(BaseName(c6seDir), L"c6se") || !IEq(BaseName(win64), L"Win64") || !IEq(BaseName(binaries), L"Binaries")) {
        why = "not under <mod>\\Binaries\\Win64\\c6se";
        return {};
    }
    std::vector<std::string> ids = ModInfoIds(Parent(binaries));
    if (ids.empty()) why = "no .modinfo with a mod id in " + U8(Parent(binaries));
    return ids;
}

static std::string JoinIds(const std::vector<std::string>& ids) {
    std::string s;
    for (const auto& id : ids) s += (s.empty() ? "" : ", ") + id;
    return s;
}

static std::string OwnerModNote(const std::vector<std::string>& ids) {
    std::string s = "mod";
    for (const auto& id : ids) s += " " + id + (IsActive(id) ? " (active)" : " (not active)");
    return s;
}

static bool ProbeCandidate(const std::wstring& path, PluginInfo& info, std::string& why) {
    memset(&info, 0, sizeof(info));
    HMODULE h = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!h) { why = "not loadable as an image (error " + std::to_string(GetLastError()) + ")"; return false; }
    const uint8_t* base = reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(h) & ~static_cast<uintptr_t>(3));
    bool ok = false;
    const IMAGE_NT_HEADERS64* nt = NtHeaders(base);
    if (!nt || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) why = "not an x64 PE image";
    else if (ExportRva(base, "Civ6PluginKind")) why = "a Civ6DllLoader plugin (exports Civ6PluginKind), not a c6se plugin";
    else {
        const uint32_t rva = ExportRva(base, "C6SEPlugin_Info");
        const uint32_t size = nt->OptionalHeader.SizeOfImage;
        if (!rva || rva + 4 > size) why = "no C6SEPlugin_Info export - not a c6se plugin";
        else {
            memcpy(&info, base + rva, std::min<size_t>(sizeof(info), size - rva));
            if (info.dataVersion != 1) why = "C6SEPlugin_Info.dataVersion is " + std::to_string(info.dataVersion) + ", not 1";
            else ok = true;
        }
    }
    FreeLibrary(h);
    return ok;
}

static void LoadPlugins() {
    State& st = *g_state;
    Log("loading c6se plugins: %zu candidate(s)", st.candidates.size());
    for (const std::wstring& path : st.candidates) {
        const std::string p8 = U8(path);
        if (!st.ownPath.empty() && SamePath(path, st.ownPath)) { Log("skip %s: this is the bridge itself", p8.c_str()); continue; }

        std::string why;
        const std::vector<std::string> owner = OwnerModIds(path, why);
        if (owner.empty()) { Log("skip %s: owning mod unknown (%s); not loaded", p8.c_str(), why.c_str()); continue; }
        bool ownerActive = false;
        for (const auto& id : owner) ownerActive = ownerActive || IsActive(id);
        if (!ownerActive) { Log("skip %s: mod %s not active in this game", p8.c_str(), JoinIds(owner).c_str()); continue; }
        PluginInfo info;
        if (!ProbeCandidate(path, info, why)) { Log("reject %s: %s", p8.c_str(), why.c_str()); continue; }
        HMODULE m = LoadLibraryW(path.c_str());
        if (!m) { Log("reject %s: LoadLibrary failed (error %lu)", p8.c_str(), GetLastError()); continue; }
        bool dup = false;
        for (const Plugin& q : st.plugins) dup = dup || q.module == m;
        if (dup) { FreeLibrary(m); Log("skip %s: same module already hosted", p8.c_str()); continue; }
        FnGetPlugin get = reinterpret_cast<FnGetPlugin>(GetProcAddress(m, "GetPlugin"));
        FnDestroyPlugin destroy = reinterpret_cast<FnDestroyPlugin>(GetProcAddress(m, "DestroyPlugin"));
        if (!get || !destroy) {
            FreeLibrary(m);
            Log("reject %s: export %s missing", p8.c_str(), !get ? "GetPlugin" : "DestroyPlugin");
            continue;
        }
        void* obj = nullptr;
        const DWORD code = SehGetPlugin(get, &g_c6se, &obj);
        if (code) {
            const int purged = PurgeModuleFromBus(m);
            Log("reject %s: GetPlugin FAULT 0x%08lx; %d bus callback(s) removed; module kept mapped (it may have hooked)",
                p8.c_str(), code, purged);
            continue;
        }
        if (!obj) {
            const int purged = PurgeModuleFromBus(m);
            FreeLibrary(m);
            Log("decline %s: GetPlugin returned null; unloaded (%d bus callback(s) removed first)", p8.c_str(), purged);
            continue;
        }
        Plugin pl;
        pl.path = path;
        pl.module = m;
        pl.object = obj;
        pl.destroy = destroy;
        pl.name = Printable(info.name, sizeof(info.name));
        pl.modId = Printable(info.pluginModId, sizeof(info.pluginModId));
        st.plugins.push_back(pl);
        Log("accept %s: name '%s', pluginModId '%s'%s; %s", p8.c_str(), pl.name.empty() ? "(none)" : pl.name.c_str(),
            pl.modId.empty() ? "(none)" : pl.modId.c_str(),
            pl.modId.empty() ? "" : (IsActive(pl.modId) ? " (active in this game)" : " (not active in this game)"),
            OwnerModNote(owner).c_str());
    }
    for (Plugin& pl : st.plugins) {
        const DWORD code = SehLoadOrder(pl.object, &pl.loadOrder);
        if (code) Log("GetPluginLoadOrder of %s: FAULT 0x%08lx, using 0", U8(BaseName(pl.path)).c_str(), code);
    }
    std::stable_sort(st.plugins.begin(), st.plugins.end(), [](const Plugin& a, const Plugin& b) { return a.loadOrder < b.loadOrder; });
    for (size_t i = 0; i < st.plugins.size(); ++i)
        Log("plugin #%zu: %s (load order %d)", i, U8(BaseName(st.plugins[i].path)).c_str(), st.plugins[i].loadOrder);
    st.pluginsLoaded = true;
}

static void UnloadPlugins() {
    State& st = *g_state;
    for (size_t k = st.plugins.size(); k-- > 0;) {
        Plugin& pl = st.plugins[k];
        const std::string n8 = U8(BaseName(pl.path));
        bool never = false;
        DWORD code = SehNeverRemove(pl.object, &never);
        if (code) Log("NeverRemove of %s: FAULT 0x%08lx - keeping it mapped", n8.c_str(), code);
        const DWORD dcode = SehDestroy(pl.destroy, pl.object);
        if (dcode) { Log("DestroyPlugin of %s: FAULT 0x%08lx - keeping it mapped", n8.c_str(), dcode); never = true; }
        const int purged = PurgeModuleFromBus(pl.module);
        if (never) {
            Log("unload %s: DestroyPlugin called; kept mapped (NeverRemove)%s", n8.c_str(), purged ? ", its bus callbacks removed" : "");
        } else {
            FreeLibrary(pl.module);
            Log("unload %s: DestroyPlugin called; FreeLibrary%s", n8.c_str(), purged ? " (its bus callbacks removed first)" : "");
        }
    }
    st.plugins.clear();
    st.pluginsLoaded = false;
}

static bool ReadActiveMods(std::string& why);

static void* __cdecl Detour_DllCreateGameContext() {
    if (!g_state || !g_state->hosting) return g_origCreate();
    State& st = *g_state;
    unsigned char payload = 0;
    if (!st.loadAttempted) {
        st.loadAttempted = true;
        Log("DllCreateGameContext: first call");
        std::string why;
        if (!ReadActiveMods(why)) {
            Log("active mod list unreadable now (%s) - not hosting this game", why.c_str());
            st.hosting = false;
            return g_origCreate();
        }
        if (IsActive(kCommunityExtensionId)) {
            Log("Community Extension (%s) is active - not hosting this game", kCommunityExtensionId);
            st.hosting = false;
            return g_origCreate();
        }
        TakeSnapshot();
        LoadPlugins();
        DiffSnapshot(-1);
        Fire(0, &payload);
        DiffSnapshot(0);
        Fire(1, &payload);
        DiffSnapshot(1);
    }
    Fire(2, &payload);
    DiffSnapshot(2);
    void* ctx = g_origCreate();
    Log("DllCreateGameContext: real function returned %p", ctx);
    Fire(3, &payload);
    DiffSnapshot(3);
    return ctx;
}

static void MaybeReleaseSnapshot() {
    if (g_state->fired5 && g_state->fired7) ReleaseSnapshot();
}

static void __fastcall Detour_StartupGame(void* self) {
    if (!g_state || !g_state->hosting) { g_origStartup(self); return; }
    PayloadStartupGame before{self};
    Fire(4, &before);
    DiffSnapshot(4);
    g_origStartup(self);
    PayloadStartupGame after{self};
    Fire(5, &after);
    DiffSnapshot(5);
    g_state->fired5 = true;
    MaybeReleaseSnapshot();
}

static void __fastcall Detour_PostInitialize(void* self, bool flag) {
    if (!g_state || !g_state->hosting) { g_origPostInit(self, flag); return; }
    PayloadPostInitialize before{self, flag};
    Fire(6, &before);
    DiffSnapshot(6);
    g_origPostInit(self, flag);
    PayloadPostInitialize after{self, flag};
    Fire(7, &after);
    DiffSnapshot(7);
    g_state->fired7 = true;
    MaybeReleaseSnapshot();
}

static bool ResolveExeHelpers(std::string& why) {
    State& st = *g_state;
    const ExeHelperSet& set = st.facts.exeKind == 1 ? kExeDx12 : kExeDx11;
    void* fn[3];
    for (int i = 0; i < 3; ++i) fn[i] = reinterpret_cast<void*>(st.exeBase + set.rva[i]);
    Log("exe active-mod functions taken at the built-in %s RVAs 0x%llx / 0x%llx / 0x%llx (code and AddrLib checked next)",
        st.facts.exeKind == 1 ? "DX12" : "DX11", static_cast<unsigned long long>(set.rva[0]),
        static_cast<unsigned long long>(set.rva[1]), static_cast<unsigned long long>(set.rva[2]));
    if (st.exeSize < set.rva[2] + 0x40) { why = "exe image smaller than expected"; return false; }
    if (!MatchPattern(fn[0], kPatGetConfiguration)) { why = "exe GetConfiguration code differs"; return false; }
    if (!MatchPattern(fn[1], kPatModCount)) { why = "exe active-mod count code differs"; return false; }
    if (!MatchPattern(fn[2], kPatModName)) { why = "exe active-mod name code differs"; return false; }
    if (RelTarget(fn[1], 10, 14) != RelTarget(fn[2], 20, 24)) { why = "exe active-mod count and name use different keys"; return false; }
    st.getCfg = reinterpret_cast<FnGetConfiguration>(fn[0]);
    st.modCount = reinterpret_cast<FnModCount>(fn[1]);
    st.modName = reinterpret_cast<FnModName>(fn[2]);
    return true;
}

static bool ReadActiveMods(std::string& why) {
    State& st = *g_state;
    static char names[kMaxMods][kModIdChars];
    int n = 0;
    void* cfg = nullptr;
    const DWORD code = SehReadMods(st.getCfg, st.modCount, st.modName, names, &n, &cfg);
    if (code) { char b[64]; sprintf_s(b, "FAULT 0x%08lx", code); why = b; return false; }
    if (!cfg) { why = "no game configuration"; return false; }
    st.activeMods.clear();
    for (int i = 0; i < n; ++i) st.activeMods.push_back(names[i]);
    return true;
}

static int Refuse(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    Log("NOT hosting c6se plugins - %s", b);
    return 0;
}

static std::wstring OwnModulePath() {
    if (g_test) return g_test->ownPath;
    HMODULE self = nullptr;
    wchar_t buf[2048];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&OwnModulePath), &self))
        return std::wstring();
    const DWORD n = GetModuleFileNameW(self, buf, 2048);
    return (n && n < 2048) ? std::wstring(buf, n) : std::wstring();
}

static int Load(HookContext* ctx) {
    if (!HookContext_IsCompatible(ctx)) return 0;
    g_api = HookAPI_Resolve(ctx);
    if (!HookAPI_RequireAll(g_api, &HookAPI::Log, &HookAPI::InstallHook, &HookAPI::ResolveByRva,
                            &HookAPI::IsImageLoaded, &HookAPI::GetImageInfo))
        return 0;
    delete g_state;
    g_state = new State();
    State& st = *g_state;
    OpenLog();
    Log("===== %s %s: OnLoad =====", kPlugin, kVersion);

    if (!g_api->IsImageLoaded(kHookImageGameCoreXP2)) return Refuse("the loaded GameCore is not Gathering Storm (XP2)");

    if (!g_test && GetModuleHandleW(kShellFile)) return Refuse("the c6se shell (%s) is loaded in this process", U8(kShellFile).c_str());
    HookImageInfo gc{};
    gc.structSize = sizeof(gc);
    if (!g_api->GetImageInfo(kHookImageGameCoreXP2, &gc) || !gc.base || !gc.imageSize) return Refuse("no GameCore XP2 image info");
    st.gameCoreBase = gc.base;
    st.gameCoreSize = gc.imageSize;
    {
        wchar_t p[1024];
        const DWORD n = GetModuleFileNameW(reinterpret_cast<HMODULE>(gc.base), p, 1024);
        Log("GameCore XP2 image: base %p, size 0x%zx, file %s", reinterpret_cast<void*>(gc.base), gc.imageSize,
            n ? U8(std::wstring(p, n)).c_str() : "?");
    }

    std::string why;
    if (!DetectHostFacts(st.facts, why)) return Refuse("%s", why.c_str());
    st.exeImage = HookCurrentExeImage(g_api);
    if (st.exeImage != (st.facts.exeKind == 1 ? kHookImageExeDx12 : kHookImageExeDx11))
        return Refuse("the loader's exe image (%d) does not match the exe name (%s)", static_cast<int>(st.exeImage),
                      U8(BaseName(st.facts.exePath)).c_str());
    HookImageInfo exe{};
    exe.structSize = sizeof(exe);
    if (!g_api->GetImageInfo(st.exeImage, &exe) || !exe.base || !exe.imageSize) return Refuse("no exe image info");
    st.exeBase = exe.base;
    st.exeSize = exe.imageSize;
    Log("exe %s (%s), platform %s, version %s", U8(st.facts.exePath).c_str(), st.facts.exeKind ? "DX12" : "DX11",
        st.facts.platform.c_str(), st.facts.version.c_str());

    if (!ResolveExeHelpers(why)) return Refuse("cannot read the active mod list: %s", why.c_str());
    if (!ReadActiveMods(why)) return Refuse("cannot read the active mod list: %s", why.c_str());
    Log("active mods in this game: %zu", st.activeMods.size());
    for (const auto& m : st.activeMods) Log("  active: %s", m.c_str());
    if (IsActive(kCommunityExtensionId))
        return Refuse("the Community Extension (%s) is active; the c6se shell would hand the game to its GameCore, which "
                      "Civ6DllLoader does not load", kCommunityExtensionId);

    st.ownPath = OwnModulePath();
    const std::vector<std::wstring> roots = CollectRoots(st.facts);
    std::vector<std::wstring> dlls;
    std::vector<ShellMod> shells;
    std::vector<std::wstring> seenRoots;
    for (const auto& r : roots) {
        bool dupRoot = false;
        for (const auto& s : seenRoots) dupRoot = dupRoot || SamePath(s, r);
        if (dupRoot) { Log("root %s: same folder as an earlier root, skipped", U8(r).c_str()); continue; }
        seenRoots.push_back(r);
        if (!IsDir(r)) { Log("root %s: missing", U8(r).c_str()); continue; }
        const size_t before = dlls.size();
        Walk(r, dlls, shells, 0);
        Log("root %s: %zu DLL(s) in c6se folders", U8(r).c_str(), dlls.size() - before);
    }
    for (const auto& d : dlls) {
        bool dup = false;
        for (const auto& c : st.candidates) dup = dup || SamePath(c, d);
        if (dup) { Log("candidate %s: listed twice, kept once", U8(d).c_str()); continue; }
        st.candidates.push_back(d);
    }

    const ShellMod* chosen = nullptr;
    for (const auto& s : shells) {
        std::string ids;
        bool active = false;
        for (const auto& id : s.modIds) { ids += " " + id; active = active || IsActive(id); }
        Log("shell mod %s:%s%s", U8(s.modRoot).c_str(), ids.empty() ? " (no .modinfo id)" : ids.c_str(), active ? " - active" : " - not active");
        if (active && !chosen) chosen = &s;
    }
    if (!chosen)
        return Refuse("no active mod ships the c6se shell (%s with %s); the real shell would not run in this game either",
                      U8(kShellFile).c_str(), U8(kAddrLibFile).c_str());
    st.addrLibPath = chosen->win64Dir + L"\\" + kAddrLibFile;
    AddrLib lib;
    if (!ReadFileBytes(st.addrLibPath, lib.data, 256u << 20) || !lib.Valid())
        return Refuse("%s is unreadable or not an AddrLib file", U8(st.addrLibPath).c_str());
    Log("AddrLib: %s (%zu bytes, SHA-256 %s)", U8(st.addrLibPath).c_str(), lib.data.size(), Sha256Hex(lib.data).c_str());

    const char* os = "Windows";
    const char* plat = st.facts.platform.c_str();
    const char* ver = st.facts.version.c_str();
    const char* exeMod = st.facts.exeKind == 1 ? "DX12" : "DX11";
    const ExeHelperSet& set = st.facts.exeKind == 1 ? kExeDx12 : kExeDx11;
    const void* helpers[3] = {reinterpret_cast<const void*>(st.getCfg), reinterpret_cast<const void*>(st.modCount),
                              reinterpret_cast<const void*>(st.modName)};
    for (int i = 0; i < 3; ++i) {
        const uint64_t rva = lib.Lookup(os, plat, ver, exeMod, set.addrLibId[i], &why);
        if (!rva) return Refuse("AddrLib has no %s/%s/%s/%s id 0x%x (%s); c6se plugins could not resolve their addresses",
                                os, plat, ver, exeMod, set.addrLibId[i], why.c_str());
        if (st.exeBase + rva != reinterpret_cast<uintptr_t>(helpers[i]))
            return Refuse("AddrLib %s id 0x%x = rva 0x%llx, but the byte-checked exe function is at rva 0x%llx", exeMod, set.addrLibId[i],
                          static_cast<unsigned long long>(rva),
                          static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(helpers[i]) - st.exeBase));
    }
    struct GcTarget { const char* name; uint32_t id; uintptr_t rva; void* addr; };
    GcTarget targets[2] = {{"Context::Instance::StartupGame", kIdStartupGame, kRvaStartupGame, nullptr},
                           {"Context::Instance::PostInitialize", kIdPostInitialize, kRvaPostInitialize, nullptr}};
    for (GcTarget& t : targets) {
        const uint64_t rva = lib.Lookup(os, plat, ver, "XP2", t.id, &why);
        if (!rva) return Refuse("AddrLib has no XP2 id 0x%x (%s) (%s)", t.id, t.name, why.c_str());
        void* viaLoader = g_api->ResolveByRva(kHookImageGameCoreXP2, t.rva);
        if (!viaLoader || reinterpret_cast<uintptr_t>(viaLoader) != st.gameCoreBase + rva)
            return Refuse("%s: AddrLib gives GameCore+0x%llx, the loader gives %p", t.name, static_cast<unsigned long long>(rva), viaLoader);
        t.addr = viaLoader;
    }
    void* create = reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(st.gameCoreBase), "DllCreateGameContext"));
    if (!create || !InModule(create, reinterpret_cast<void*>(st.gameCoreBase), st.gameCoreSize))
        return Refuse("the GameCore has no DllCreateGameContext export");

    BuildMainObject(st, lib);

    if (!g_api->InstallHook(targets[0].addr, reinterpret_cast<void*>(&Detour_StartupGame), reinterpret_cast<void**>(&g_origStartup)) || !g_origStartup)
        return Refuse("InstallHook failed on %s", targets[0].name);
    if (!g_api->InstallHook(targets[1].addr, reinterpret_cast<void*>(&Detour_PostInitialize), reinterpret_cast<void**>(&g_origPostInit)) || !g_origPostInit)
        return Refuse("InstallHook failed on %s", targets[1].name);
    if (!g_api->InstallHook(create, reinterpret_cast<void*>(&Detour_DllCreateGameContext), reinterpret_cast<void**>(&g_origCreate)) || !g_origCreate)
        return Refuse("InstallHook failed on DllCreateGameContext");
    st.hosting = true;
    Log("hosting: %zu c6se candidate DLL(s); they are loaded when the game calls DllCreateGameContext; hooks on "
        "DllCreateGameContext %p, StartupGame %p, PostInitialize %p", st.candidates.size(), create, targets[0].addr, targets[1].addr);
    return 1;
}

static void Unload() {
    if (!g_state) { CloseLog(); return; }
    State& st = *g_state;
    Log("OnUnload (inside the exe's UnloadDLL, before it calls DllDestroyGameContext)");
    if (st.pluginsLoaded) {
        unsigned char payload = 0;
        Fire(8, &payload);
        ReleaseSnapshot();
        RepairOverlaps();
        Fire(9, &payload);
        UnloadPlugins();
        FreeBusStorage();
    } else {
        Log("no c6se plugin was loaded in this game");
    }
    st.hosting = false;
    Log("===== %s %s: done =====", kPlugin, kVersion);
    delete g_state;
    g_state = nullptr;
    CloseLog();
}

}

extern "C" __declspec(dllexport) int OnLoad(HookContext* ctx) {
    const int ok = c6sebridge::Load(ctx);
    if (!ok) c6sebridge::CloseLog();
    return ok;
}
extern "C" __declspec(dllexport) void OnUnload() { c6sebridge::Unload(); }

#ifndef C6SEBRIDGE_NO_DLLMAIN
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(module);
    return TRUE;
}
#endif
