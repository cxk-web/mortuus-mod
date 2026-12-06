// scan5: class histogram over the GC heap — proves what the heap iteration actually sees.
#include "il2cpp_api.h"
#include <stdio.h>
#include <string>
#include <map>
#include <vector>
#include <algorithm>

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
    BIND(class_get_name); BIND(class_get_namespace); BIND(class_from_name);
    BIND(object_get_class); BIND(thread_attach); BIND(gc_foreach_heap);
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
static std::map<std::string, long> g_hist;
static std::map<std::string, Il2CppClass*> g_ptrs;
static void Cb(Il2CppObject* o, void*) {
    if (!o) return;
    Il2CppClass* k = g_api.object_get_class(o);
    if (!k) return;
    const char* n = g_api.class_get_name(k);
    const char* ns = g_api.class_get_namespace(k);
    std::string key = std::string(ns && *ns ? std::string(ns) + "." : "") + n;
    g_hist[key]++;
    g_ptrs[key] = k;
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\scan5.log", "w");
    if (!g_log) return 1;
    L("== scan5 histogram ==");
    Il2CppBind();
    g_api.thread_attach(g_api.domain_get());
    g_api.gc_foreach_heap(Cb, nullptr);
    std::vector<std::pair<long, std::string>> v;
    for (auto& kv : g_hist) v.push_back({ kv.second, kv.first });
    std::sort(v.rbegin(), v.rend());
    L("distinct classes=%zu total=%ld", v.size(), (long)([&] { long t = 0; for (auto& p : v) t += p.first; return t; }()));
    L("-- top 30 by count");
    for (size_t i = 0; i < v.size() && i < 30; ++i) L("  %6ld %s", v[i].first, v[i].second.c_str());
    L("-- keyword matches");
    const char* kws[] = { "Waves", "Roguelike", "Zombie", "Camera", "Transform", "NetPlayer", "blb", "bvz", "boj", "blq" };
    for (auto& kw : kws) {
        for (auto& kv : g_hist) {
            if (kv.first.find(kw) != std::string::npos) {
                L("  [%s] %6ld %s  klass=%p", kw, kv.second, kv.first.c_str(), (void*)g_ptrs[kv.first]);
            }
        }
    }
    // compare with class_from_name pointers
    const char* probes[] = { "bvz", "blb", "blq", "boj" };
    for (auto& p : probes) {
        Il2CppClass* k = FindClass("", p);
        L("class_from_name %s = %p", p, (void*)k);
    }
    Il2CppClass* kw2 = FindClass("Brutalist.Dungeon", "DungeonWaves");
    L("class_from_name DungeonWaves = %p", (void*)kw2);
    L("== done ==");
    fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
