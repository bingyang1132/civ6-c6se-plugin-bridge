#ifndef CIV6_PLUGIN_GAMECORE
#define CIV6_PLUGIN_GAMECORE
#endif
#include "HookAPI.h"
#include <bcrypt.h>
#include <shlobj.h>
#include <share.h>
#include <stdarg.h>
#include <stdio.h>
#include <wctype.h>
#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#pragma comment(lib, "version.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace c6sebridge {

static const char* const kPlugin  = "C6SEBridge";
static const char* const kVersion = "0.3.0";

static const char* const kCommunityExtensionId = "3351473b-0746-417a-a618-2b66a04d8f3d";
static const wchar_t* const kShellFile    = L"GameCore_Loader_FinalRelease.dll";
static const wchar_t* const kOldShellFile = L"GameCore_XP2_Loader_FinalRelease.dll";
static const wchar_t* const kAddrLibFile  = L"AddrLib.bin";

struct ExeHelperSet { uintptr_t rva[3]; };
static const ExeHelperSet kExeDx11 = { {0x100240, 0x1003d0, 0x1003f0} };
static const ExeHelperSet kExeDx12 = { {0x100c00, 0x100d90, 0x100db0} };

static const char kPatGetConfiguration[] = "48 83 EC 38 48 8B 05 ?? ?? ?? ?? 48 85 C0 75 54";

static const char kPatModCount[] = "48 8B 89 88 00 00 00 48 8D 15 ?? ?? ?? ?? E9 ?? ?? ?? ??";

static const char kPatModName[] = "48 8B 89 88 00 00 00 4C 8D 0D ?? ?? ?? ?? 44 8B C2 48 8D 15 ?? ?? ?? ?? E9 ?? ?? ?? ??";

typedef void* (__fastcall* FnGetConfiguration)();
typedef int (__fastcall* FnModCount)(void* config);
typedef const char* (__fastcall* FnModName)(void* config, int index);
typedef void* (__cdecl* FnCreateGameContext)();
typedef void (__cdecl* FnDestroyGameContext)(void* context);

struct TestHooks {
    std::wstring exePath;
    std::string platform;
    std::string version;
    uint64_t versionPacked = 0;
    uint32_t exeKind = 0;
    std::vector<std::wstring> roots;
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

static DWORD SehCreate(FnCreateGameContext fn, void** out) {
    __try { *out = fn(); return 0; } __except (EXCEPTION_EXECUTE_HANDLER) { *out = nullptr; return GetExceptionCode(); }
}
static DWORD SehDestroyContext(FnDestroyGameContext fn, void* context) {
    __try { fn(context); return 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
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
    bool current = false;
    uint32_t stamp = 0;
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

static uint32_t PeTimeStamp(const std::wstring& path) {
    std::vector<uint8_t> b;
    if (!ReadFileBytes(path, b, 64u << 20) || b.size() < 0x200) return 0;
    const IMAGE_NT_HEADERS64* nt = NtHeaders(b.data());
    return nt ? nt->FileHeader.TimeDateStamp : 0;
}

static void FindShellMods(const std::wstring& root, std::vector<ShellMod>& out) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW((root + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        ShellMod m;
        m.modRoot = root + L"\\" + fd.cFileName;
        m.win64Dir = m.modRoot + L"\\Binaries\\Win64";
        if (!IsFile(m.win64Dir + L"\\" + kAddrLibFile)) continue;
        m.current = IsFile(m.win64Dir + L"\\" + kShellFile);
        if (!m.current && !IsFile(m.win64Dir + L"\\" + kOldShellFile)) continue;
        if (m.current) m.stamp = PeTimeStamp(m.win64Dir + L"\\" + kShellFile);
        m.modIds = ModInfoIds(m.modRoot);
        out.push_back(m);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

struct Overlap {
    uintptr_t addr = 0;
    std::vector<uint8_t> before;
    std::vector<uint8_t> pristine;
};
struct Section { uintptr_t addr; size_t size; std::vector<uint8_t> s0; };

struct State {
    bool hosting = false;
    bool shellTried = false;
    bool shellRunning = false;
    HostFacts facts;
    HookImageId exeImage = kHookImageInvalid;
    uintptr_t exeBase = 0;
    size_t exeSize = 0;
    uintptr_t gameCoreBase = 0;
    size_t gameCoreSize = 0;
    std::wstring shellPath;
    HMODULE shell = nullptr;
    FnCreateGameContext shellCreate = nullptr;
    FnDestroyGameContext shellDestroy = nullptr;
    void* vanillaDestroy = nullptr;
    void* context = nullptr;
    std::vector<std::string> activeMods;
    std::vector<Section> snapshot;
    std::vector<std::pair<uintptr_t, uintptr_t>> knownRuns;
    std::vector<Overlap> overlaps;
    FnGetConfiguration getCfg = nullptr;
    FnModCount modCount = nullptr;
    FnModName modName = nullptr;
};
static State* g_state = nullptr;
static FnCreateGameContext g_origCreate = nullptr;

static bool g_inShell = false;
static int g_innerCalls = 0;
static void* g_innerContext = nullptr;

static bool InModule(const void* p, const void* base, size_t size) {
    const uintptr_t a = reinterpret_cast<uintptr_t>(p), b = reinterpret_cast<uintptr_t>(base);
    return size && a >= b && a < b + size;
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

static void DiffSnapshot(const char* when) {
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
        Log("  %s: c6se code change at GameCore+0x%llx (%llu byte(s))%s", when,
            static_cast<unsigned long long>(r.first - st.gameCoreBase), static_cast<unsigned long long>(r.second - r.first),
            !havePristine ? " - file bytes unavailable, not checked" :
            overlap ? " - OVERLAP: the code there had already been changed before the c6se plugins ran (a Civ6DllLoader "
                      "hook or patch); the c6se hook sits on top of it; after the shell's teardown the file's original bytes are "
                      "written back if the plugin restored the older, already released hook" : "");
        if (overlap) st.overlaps.push_back(std::move(ov));
    }
    if (fresh) Log("%s: %d new c6se code change(s), %zu overlap(s) so far", when, fresh, st.overlaps.size());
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

static bool IsActive(const std::string& id) {
    for (const auto& m : g_state->activeMods) if (!_stricmp(m.c_str(), id.c_str())) return true;
    return false;
}

static std::vector<std::string> OwnerModIds(const std::wstring& c6seDir, std::string& why) {
    const std::wstring win64 = Parent(c6seDir), binaries = Parent(win64);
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

static std::mutex g_findLock;
static std::map<HANDLE, bool> g_findHide;
static int g_c6seFolders = 0, g_hiddenDlls = 0;

static bool IsDllName(const wchar_t* name) {
    const size_t n = wcslen(name);
    return n >= 5 && !_wcsicmp(name + n - 4, L".dll");
}

static bool HideDllsFor(const std::wstring& pattern) {
    if (!g_state) return false;
    const std::wstring dir = FullPath(Parent(pattern));
    if (!IEq(BaseName(dir), L"c6se")) return false;
    ++g_c6seFolders;
    std::string why;
    const std::vector<std::string> owner = OwnerModIds(dir, why);
    if (owner.empty()) { Log("c6se folder %s: owning mod unknown (%s); its DLLs are hidden from the shell", U8(dir).c_str(), why.c_str()); return true; }
    for (const auto& id : owner)
        if (IsActive(id)) { Log("c6se folder %s: mod %s active; left to the shell", U8(dir).c_str(), id.c_str()); return false; }
    Log("c6se folder %s: mod %s not active in this game; its DLLs are hidden from the shell", U8(dir).c_str(), JoinIds(owner).c_str());
    return true;
}

static BOOL WINAPI Filter_FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW fd) {
    bool hide = false;
    {
        std::lock_guard<std::mutex> lock(g_findLock);
        const auto it = g_findHide.find(h);
        hide = it != g_findHide.end() && it->second;
    }
    for (;;) {
        if (!FindNextFileW(h, fd)) return FALSE;
        if (!hide || (fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !IsDllName(fd->cFileName)) return TRUE;
        ++g_hiddenDlls;
    }
}

static HANDLE FilterFirst(HANDLE h, const wchar_t* pattern, LPWIN32_FIND_DATAW fd) {
    if (h == INVALID_HANDLE_VALUE || !pattern) return h;
    const DWORD err = GetLastError();
    const bool hide = HideDllsFor(pattern);
    {
        std::lock_guard<std::mutex> lock(g_findLock);
        g_findHide[h] = hide;
    }
    if (hide && !(fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && IsDllName(fd->cFileName)) {
        ++g_hiddenDlls;
        if (!Filter_FindNextFileW(h, fd)) {
            FindClose(h);
            SetLastError(ERROR_FILE_NOT_FOUND);
            return INVALID_HANDLE_VALUE;
        }
    }
    SetLastError(err);
    return h;
}
static HANDLE WINAPI Filter_FindFirstFileW(LPCWSTR pattern, LPWIN32_FIND_DATAW fd) {
    return FilterFirst(FindFirstFileW(pattern, fd), pattern, fd);
}
static HANDLE WINAPI Filter_FindFirstFileExW(LPCWSTR pattern, FINDEX_INFO_LEVELS level, LPVOID data, FINDEX_SEARCH_OPS op,
                                             LPVOID filter, DWORD flags) {
    return FilterFirst(FindFirstFileExW(pattern, level, data, op, filter, flags), pattern, static_cast<LPWIN32_FIND_DATAW>(data));
}

struct ImportSwap { const char* name; void* to; void** slot; void* from; };
static ImportSwap g_swaps[] = {
    {"FindFirstFileW", reinterpret_cast<void*>(&Filter_FindFirstFileW), nullptr, nullptr},
    {"FindFirstFileExW", reinterpret_cast<void*>(&Filter_FindFirstFileExW), nullptr, nullptr},
    {"FindNextFileW", reinterpret_cast<void*>(&Filter_FindNextFileW), nullptr, nullptr},
};

static bool WriteSlot(void** slot, void* value) {
    DWORD old = 0, tmp = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    *slot = value;
    VirtualProtect(slot, sizeof(void*), old, &tmp);
    return true;
}

static void** FindImportSlot(HMODULE m, const char* name) {
    uint8_t* base = reinterpret_cast<uint8_t*>(m);
    const IMAGE_NT_HEADERS64* nt = NtHeaders(base);
    if (!nt) return nullptr;
    const IMAGE_DATA_DIRECTORY& d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!d.VirtualAddress) return nullptr;
    for (const IMAGE_IMPORT_DESCRIPTOR* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + d.VirtualAddress); imp->Name; ++imp) {
        if (!imp->OriginalFirstThunk) continue;
        const IMAGE_THUNK_DATA64* names = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + imp->OriginalFirstThunk);
        IMAGE_THUNK_DATA64* slots = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + imp->FirstThunk);
        for (size_t i = 0; names[i].u1.AddressOfData; ++i) {
            if (IMAGE_SNAP_BY_ORDINAL64(names[i].u1.Ordinal)) continue;
            const IMAGE_IMPORT_BY_NAME* n = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names[i].u1.AddressOfData);
            if (!strcmp(reinterpret_cast<const char*>(n->Name), name)) return reinterpret_cast<void**>(&slots[i].u1.Function);
        }
    }
    return nullptr;
}

static void RemoveFilter() {
    for (ImportSwap& s : g_swaps) {
        if (s.slot) WriteSlot(s.slot, s.from);
        s.slot = nullptr;
    }
    std::lock_guard<std::mutex> lock(g_findLock);
    g_findHide.clear();
}

static bool InstallFilter(HMODULE shell) {
    int first = 0;
    bool next = false, ok = true;
    for (ImportSwap& s : g_swaps) {
        void** slot = FindImportSlot(shell, s.name);
        if (!slot) continue;
        s.from = *slot;
        if (!WriteSlot(slot, s.to)) { ok = false; break; }
        s.slot = slot;
        if (!strcmp(s.name, "FindNextFileW")) next = true; else ++first;
    }
    if (ok && next && first) return true;
    RemoveFilter();
    return false;
}

static void DropShell() {
    State& st = *g_state;
    if (!st.shell) return;
    RemoveFilter();
    FreeLibrary(st.shell);
    st.shell = nullptr;
}

static bool LoadShell() {
    State& st = *g_state;
    if (GetModuleHandleW(kShellFile)) Log("note: a %s is already in this process", U8(kShellFile).c_str());
    st.shell = LoadLibraryExW(st.shellPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!st.shell) { Log("LoadLibrary of the shell failed (error %lu): %s", GetLastError(), U8(st.shellPath).c_str()); return false; }
    st.shellCreate = reinterpret_cast<FnCreateGameContext>(GetProcAddress(st.shell, "DllCreateGameContext"));
    st.shellDestroy = reinterpret_cast<FnDestroyGameContext>(GetProcAddress(st.shell, "DllDestroyGameContext"));
    const size_t size = ImageSize(st.shell);

    if (!InModule(reinterpret_cast<const void*>(st.shellCreate), st.shell, size) ||
        !InModule(reinterpret_cast<const void*>(st.shellDestroy), st.shell, size)) {
        Log("the shell does not export its own DllCreateGameContext / DllDestroyGameContext");
        DropShell();
        return false;
    }
    if (!InstallFilter(st.shell)) { Log("the shell's file listing imports were not found; not running it"); DropShell(); return false; }
    Log("shell loaded at %p: %s", static_cast<void*>(st.shell), U8(st.shellPath).c_str());
    return true;
}

static bool ReadActiveMods(std::string& why);

static void* __cdecl Detour_DllCreateGameContext() {
    if (g_inShell) {
        ++g_innerCalls;
        DiffSnapshot("before the vanilla DllCreateGameContext");
        g_innerContext = g_origCreate();
        return g_innerContext;
    }
    if (!g_state || !g_state->hosting) return g_origCreate();
    State& st = *g_state;
    if (!st.shellTried) {
        st.shellTried = true;
        Log("DllCreateGameContext: first call");
        std::string why;
        if (!ReadActiveMods(why)) Log("active mod list unreadable now (%s) - not running the shell", why.c_str());
        else if (IsActive(kCommunityExtensionId)) Log("Community Extension is active - not running the shell");
        else if (LoadShell()) TakeSnapshot();
    }
    if (!st.shell) return g_origCreate();

    g_inShell = true;
    g_innerCalls = 0;
    g_innerContext = nullptr;
    void* ctx = nullptr;
    const DWORD code = SehCreate(st.shellCreate, &ctx);
    g_inShell = false;
    Log("shell DllCreateGameContext: %s 0x%08lx, returned %p; it called the vanilla function %d time(s) (%p); c6se folders listed %d, DLLs hidden %d",
        code ? "FAULT" : "ok", code, ctx, g_innerCalls, g_innerContext, g_c6seFolders, g_hiddenDlls);
    DiffSnapshot("after DllCreateGameContext");
    ReleaseSnapshot();
    if (code) {

        Log("the shell failed; c6se mods do not work in this game, the game goes on without them (shell kept mapped)");
        RemoveFilter();
        st.shell = nullptr;
        st.shellRunning = false;
        return g_innerCalls ? g_innerContext : g_origCreate();
    }
    if (!g_innerCalls) Log("WARNING: the shell did not call the vanilla DllCreateGameContext of this GameCore");
    st.shellRunning = true;
    if (!ctx) ctx = g_innerCalls ? g_innerContext : g_origCreate();
    st.context = ctx;
    return ctx;
}

static void TearDownShell() {
    State& st = *g_state;
    uint8_t* target = static_cast<uint8_t*>(st.vanillaDestroy);
    const uint8_t kRet = 0xC3;
    const uint8_t saved = *target;
    DWORD old = 0, tmp = 0;
    if (!VirtualProtect(target, 1, PAGE_EXECUTE_READWRITE, &old)) {

        Log("vanilla DllDestroyGameContext not writable (error %lu); shell teardown skipped, shell kept mapped", GetLastError());
        RemoveFilter();
        st.shell = nullptr;
        return;
    }
    *target = kRet;
    FlushInstructionCache(GetCurrentProcess(), target, 1);
    const DWORD code = SehDestroyContext(st.shellDestroy, st.context);
    if (*target == kRet) *target = saved;
    else Log("WARNING: DllDestroyGameContext was rewritten during the shell's teardown; left as it is now");
    VirtualProtect(target, 1, old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), target, 1);
    Log("shell DllDestroyGameContext: %s 0x%08lx", code ? "FAULT" : "ok", code);
    RepairOverlaps();
    if (code) { Log("shell kept mapped"); RemoveFilter(); st.shell = nullptr; return; }
    DropShell();
    Log(GetModuleHandleW(kShellFile) ? "shell released, but something still keeps it in the process" : "shell released");
}

static bool ResolveExeHelpers(std::string& why) {
    State& st = *g_state;
    const ExeHelperSet& set = st.facts.exeKind == 1 ? kExeDx12 : kExeDx11;
    void* fn[3];
    for (int i = 0; i < 3; ++i) fn[i] = reinterpret_cast<void*>(st.exeBase + set.rva[i]);
    Log("exe active-mod functions taken at the built-in %s RVAs 0x%llx / 0x%llx / 0x%llx (code checked next)",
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
    Log("NOT running the c6se shell - %s", b);
    return 0;
}

static int Load(HookContext* ctx) {
    if (!HookContext_IsCompatible(ctx)) return 0;
    g_api = HookAPI_Resolve(ctx);
    if (!HookAPI_RequireAll(g_api, &HookAPI::Log, &HookAPI::InstallHook, &HookAPI::IsImageLoaded, &HookAPI::GetImageInfo))
        return 0;
    delete g_state;
    g_state = new State();
    State& st = *g_state;
    OpenLog();
    Log("===== %s %s: OnLoad =====", kPlugin, kVersion);

    if (!g_api->IsImageLoaded(kHookImageGameCoreXP2)) return Refuse("the loaded GameCore is not Gathering Storm (XP2)");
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

    std::vector<ShellMod> shells;
    std::vector<std::wstring> seenRoots;
    for (const auto& r : CollectRoots(st.facts)) {
        bool dup = false;
        for (const auto& s : seenRoots) dup = dup || SamePath(s, r);
        if (dup) continue;
        seenRoots.push_back(r);
        const size_t before = shells.size();
        if (IsDir(r)) FindShellMods(r, shells);
        Log("root %s: %s, %zu c6se shell(s)", U8(r).c_str(), IsDir(r) ? "ok" : "missing", shells.size() - before);
    }

    const ShellMod* chosen = nullptr;
    bool oldOnly = false;
    for (const auto& s : shells) {
        bool active = false;
        for (const auto& id : s.modIds) active = active || IsActive(id);
        Log("shell mod %s: %s - %s, %s", U8(s.modRoot).c_str(), s.modIds.empty() ? "(no .modinfo id)" : JoinIds(s.modIds).c_str(),
            active ? "active" : "not active", s.current ? "new c6se" : "old c6se (before 2026-12-31)");
        if (!active) continue;
        if (!s.current) { oldOnly = true; continue; }
        if (!chosen || s.stamp > chosen->stamp) chosen = &s;
    }
    if (!chosen)
        return Refuse(oldOnly ? "the active c6se mod still has the old c6se shell (%s); this version needs the new one (%s): update that mod"
                              : "no active mod ships the c6se shell (old %s, new %s)", U8(kOldShellFile).c_str(), U8(kShellFile).c_str());
    st.shellPath = chosen->win64Dir + L"\\" + kShellFile;
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(st.shellPath, bytes, 64u << 20)) return Refuse("%s is unreadable", U8(st.shellPath).c_str());
    Log("shell: %s (%zu bytes, SHA-256 %s)", U8(st.shellPath).c_str(), bytes.size(), Sha256Hex(bytes).c_str());

    const HMODULE gcm = reinterpret_cast<HMODULE>(st.gameCoreBase);
    void* create = reinterpret_cast<void*>(GetProcAddress(gcm, "DllCreateGameContext"));
    st.vanillaDestroy = reinterpret_cast<void*>(GetProcAddress(gcm, "DllDestroyGameContext"));
    if (!InModule(create, gcm, st.gameCoreSize) || !InModule(st.vanillaDestroy, gcm, st.gameCoreSize))
        return Refuse("the GameCore lacks DllCreateGameContext / DllDestroyGameContext");
    g_inShell = false;
    g_c6seFolders = g_hiddenDlls = 0;
    if (!g_api->InstallHook(create, reinterpret_cast<void*>(&Detour_DllCreateGameContext), reinterpret_cast<void**>(&g_origCreate)) || !g_origCreate)
        return Refuse("InstallHook failed on DllCreateGameContext");
    st.hosting = true;
    Log("ready: the shell is loaded when the game calls DllCreateGameContext (%p)", create);
    return 1;
}

static void Unload() {
    if (!g_state) { CloseLog(); return; }
    State& st = *g_state;
    Log("OnUnload (inside the exe's UnloadDLL, before it calls DllDestroyGameContext)");
    ReleaseSnapshot();
    if (st.shell && st.shellRunning) TearDownShell();
    else { RepairOverlaps(); Log("the c6se shell did not run in this game"); }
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
