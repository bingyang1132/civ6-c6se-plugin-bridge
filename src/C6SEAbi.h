#pragma once
#include <stddef.h>
#include <stdint.h>

namespace c6se {

struct RawWStr {
    union { wchar_t buf[8]; const wchar_t* ptr; } u;
    uint64_t size;
    uint64_t cap;
};

struct RawStr {
    union { char buf[16]; const char* ptr; } u;
    uint64_t size;
    uint64_t cap;
};
template <typename T> struct RawVec { T* begin; T* end; T* cap; };

struct AddrLibRec { char name[16]; uint64_t off; };

struct Environment {
    RawWStr addrLibPath;
    RawStr  os;
    RawStr  platform;
    RawStr  version;
    uint8_t header[0x28];
    RawVec<AddrLibRec> osDir;
};

struct ModuleInfo {
    RawWStr  os;
    RawWStr  platform;
    RawWStr  exePath;
    RawWStr  unused60;
    uint8_t  gap80[0x128 - 0x80];
    uint64_t exeVersion;
    uint64_t exeBase;
    uint32_t exeKind;
    uint8_t  gap13c[0x228 - 0x13c];
    uint64_t gameCoreBase;
    uint32_t gameCoreKind;
    uint32_t pad234;
};

struct BusElem {
    void* ctx;
    void (*fn)(void* ctx, void* payload);
    void (*ctxDeleter)(void* ctx);
    int32_t priority;
    int32_t pad;
};
static const int kEventCount = 11;
struct EventBus {
    uint32_t tag;
    uint32_t pad;
    RawVec<BusElem> events[kEventCount];
};

struct PayloadStartupGame { void* contextInstance; };
struct PayloadPostInitialize { void* contextInstance; bool flag; };

struct C6SEObject {
    void* const* vtbl;
    Environment  env;
    ModuleInfo   moduleInfo;
    EventBus     bus;
    uint8_t      tail[0x100];
};

struct PluginInfo {
    uint32_t dataVersion;
    char     pluginModId[64];
    char     name[256];
    char     authors[256];
    uint32_t pluginVersion;
};

static const size_t kSlotLoadOrder   = 0x28;
static const size_t kSlotNeverRemove = 0x30;

static const size_t kSlotModuleInfo  = 0x08;
static const size_t kSlotEnvironment = 0x10;
static const size_t kSlotNull        = 0x18;
static const size_t kSlotBus         = 0x20;

static_assert(sizeof(RawWStr) == 0x20 && sizeof(RawStr) == 0x20 && sizeof(RawVec<int>) == 0x18, "string/vector");
static_assert(sizeof(AddrLibRec) == 0x18, "AddrLib record");
static_assert(offsetof(Environment, os) == 0x20 && offsetof(Environment, platform) == 0x40, "env names");
static_assert(offsetof(Environment, version) == 0x60 && offsetof(Environment, header) == 0x80, "env version");
static_assert(offsetof(Environment, osDir) == 0xa8 && sizeof(Environment) == 0xc0, "env OS dir");
static_assert(offsetof(ModuleInfo, exeVersion) == 0x128 && offsetof(ModuleInfo, exeBase) == 0x130, "mi exe");
static_assert(offsetof(ModuleInfo, exeKind) == 0x138, "mi exe kind");
static_assert(offsetof(ModuleInfo, gameCoreBase) == 0x228 && offsetof(ModuleInfo, gameCoreKind) == 0x230, "mi gc");
static_assert(sizeof(ModuleInfo) == 0x238, "module info");
static_assert(sizeof(BusElem) == 0x20 && offsetof(BusElem, priority) == 0x18, "bus element");
static_assert(offsetof(EventBus, events) == 0x08 && sizeof(EventBus) == 0x110, "bus");
static_assert(offsetof(C6SEObject, env) == 0x08 && offsetof(C6SEObject, moduleInfo) == 0xc8, "C6SE env/mi");
static_assert(offsetof(C6SEObject, bus) == 0x300, "C6SE bus");
static_assert(offsetof(PluginInfo, pluginModId) == 4 && offsetof(PluginInfo, name) == 0x44, "info");
static_assert(sizeof(PluginInfo) == 0x248, "info size");

}
