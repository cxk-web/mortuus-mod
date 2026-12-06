// scan4: heap enumeration sanity — count objects and match known classes.
#include "il2cpp_api.h"
#include <stdio.h>
#include <string>
#include <vector>

Il2CppApi g_api{};
static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;
static void L(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}
template <typename T> static bool BindFn(T& fn, const char* name) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    fn = ga ? (T)GetProcAddress(ga, name) : nullptr;
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("MISSING il2cpp_" #n); g_missing++; } } while (0)
bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(image_get_name); BIND(image_get_class_count); BIND(image_get_class);
    BIND(class_get_name); BIND(class_get_namespace); BIND(class_get_parent);
    BIND(class_from_name); BIND(object_get_class); BIND(thread_attach);
    BIND(gc_foreach_heap); BIND(class_instance_size); BIND(field_get_offset);
    BIND(class_get_field_from_name); BIND(field_static_get_value);
    return g_missing == 0;
}
static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name);
        if (c) return c;
    }
    return nullptr;
}

struct Ctx {
    Il2CppClass* bvz; Il2CppClass* blb; Il2CppClass* waves; Il2CppClass* rogue;
    Il2CppClass* cam; Il2CppClass* enemyStats;
    long total; long zombies; long wavesN; long rogueN; long cams; long stats;
    std::vector<void*> waveList; std::vector<void*> rogueList;
};
static void Cb(Il2CppObject* o, void* ud) {
    Ctx* c = (Ctx*)ud;
    if (!o) return;
    c->total++;
    Il2CppClass* k = g_api.object_get_class(o);
    if (!k) return;
    if (k == c->bvz || k == c->blb) c->zombies++;
    if (k == c->waves) { c->wavesN++; if (c->waveList.size() < 8) c->waveList.push_back(o); }
    if (k == c->rogue) { c->rogueN++; if (c->rogueList.size() < 8) c->rogueList.push_back(o); }
    if (k == c->cam) c->cams++;
    if (k == c->enemyStats) c->stats++;
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\scan4.log", "w");
    if (!g_log) return 1;
    L("== scan4 heap ==");
    Il2CppBind();
    g_api.thread_attach(g_api.domain_get());
    Ctx c{};
    c.bvz = FindClass("", "bvz");
    c.blb = FindClass("", "blb");
    c.waves = FindClass("Brutalist.Dungeon", "DungeonWaves");
    c.rogue = FindClass("Brutalist.Dungeon", "DungeonRoguelike");
    c.cam = FindClass("UnityEngine", "Camera");
    c.enemyStats = FindClass("Game.Shared", "EnemyStats");
    L("classes bvz=%p blb=%p waves=%p rogue=%p cam=%p stats=%p",
      (void*)c.bvz, (void*)c.blb, (void*)c.waves, (void*)c.rogue, (void*)c.cam, (void*)c.enemyStats);
    g_api.gc_foreach_heap(Cb, &c);
    L("heap total=%ld zombies=%ld waves=%ld rogue=%ld cams=%ld enemyStats=%ld",
      c.total, c.zombies, c.wavesN, c.rogueN, c.cams, c.stats);
    for (void* w : c.waveList) L("waves inst %p", w);
    for (void* r : c.rogueList) L("rogue inst %p", r);
    if (!c.waveList.empty()) {
        char* w = (char*)c.waveList[0];
        int round = 0; memcpy(&round, w + 0x114, 4);
        int cap = 0; memcpy(&cap, w + 0x12C, 4);
        float conc = 0; memcpy(&conc, w + 0x130, 4);
        float rate = 0; memcpy(&rate, w + 0x11C, 4);
        float regen = 0, rdelay = 0; unsigned char hr = 0;
        memcpy(&regen, w + 0x158, 4); memcpy(&rdelay, w + 0x154, 4); memcpy(&hr, w + 0x150, 1);
        L("waves round=%d cap=%d conc=%.3f rate=%.3f regen=%d delay=%.2f perSec=%.3f", round, cap, conc, rate, hr, rdelay, regen);
    }
    L("== done ==");
    fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
