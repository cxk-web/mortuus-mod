// scan6: safe singleton discovery through System.Type + Object.FindObjectsOfTypeAll.
#include "il2cpp_api.h"
#include <stdio.h>
#include <string>
#include <vector>

Il2CppApi g_api{};
static Il2CppType* (*p_class_get_type)(Il2CppClass*) = nullptr;
static Il2CppObject* (*p_type_get_object)(const Il2CppType*) = nullptr;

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
    BIND(class_get_field_from_name); BIND(class_get_method_from_name);
    BIND(runtime_invoke); BIND(field_static_get_value); BIND(field_static_set_value);
    BIND(class_instance_size); BIND(array_length); BIND(class_is_valuetype);
    BIND(class_from_il2cpp_type); BIND(field_get_offset); BIND(field_get_name);
    BIND(field_get_type); BIND(field_get_flags); BIND(class_get_fields);
    BIND(method_get_name); BIND(method_get_param_count); BIND(string_length);
    if (!BindFn(p_class_get_type, "il2cpp_class_get_type")) { L("MISSING class_get_type"); g_missing++; }
    if (!BindFn(p_type_get_object, "il2cpp_type_get_object")) { L("MISSING type_get_object"); g_missing++; }
    return g_missing == 0;
}
static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        if (Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name)) return c;
    }
    return nullptr;
}
static FieldInfo* FindField(Il2CppClass* k, const char* name) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (FieldInfo* f = g_api.class_get_field_from_name(c, name)) return f;
    return nullptr;
}
static const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, name, argc)) return m;
    return nullptr;
}
static std::string ClsName(void* o) {
    if (!o) return "null";
    Il2CppClass* k = g_api.object_get_class((Il2CppObject*)o);
    if (!k) return "?";
    const char* n = g_api.class_get_name(k);
    const char* ns = g_api.class_get_namespace(k);
    return (ns && *ns) ? std::string(ns) + "." + n : std::string(n);
}
static Il2CppClass* kObj = nullptr;
static const MethodInfo* mFindAllByType = nullptr;     // FindObjectsOfTypeAll(Type)
static const MethodInfo* mFindByType = nullptr;        // FindObjectsOfType(Type)

static std::vector<void*> FindAll(Il2CppClass* k, bool inactiveToo) {
    std::vector<void*> out;
    if (!k || !kObj) return out;
    const Il2CppType* t = p_class_get_type(k);
    if (!t) { L("  class_get_type(%p) null", (void*)k); return out; }
    Il2CppObject* typeObj = p_type_get_object(t);
    if (!typeObj) { L("  type_get_object null"); return out; }
    const MethodInfo* m = inactiveToo ? mFindAllByType : mFindByType;
    void* argv[1] = { typeObj };
    Il2CppObject* exc = nullptr;
    Il2CppObject* arr = g_api.runtime_invoke(m, nullptr, argv, &exc);
    if (exc) L("  invoke threw");
    if (!arr) { L("  result null"); return out; }
    int32_t len = 0; memcpy(&len, (char*)arr + 0x18, 4);
    for (int32_t i = 0; i < len; ++i) {
        void* item = nullptr; memcpy(&item, (char*)arr + 0x20 + (size_t)i * 8, 8);
        if (item) out.push_back(item);
    }
    return out;
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\scan6.log", "w");
    if (!g_log) return 1;
    L("== scan6 findall ==");
    Il2CppBind();
    L("missing=%d", g_missing);
    g_api.thread_attach(g_api.domain_get());

    kObj = FindClass("UnityEngine", "Object");
    mFindAllByType = FindMethod(kObj, "FindObjectsOfTypeAll", 1);
    mFindByType = FindMethod(kObj, "FindObjectsOfType", 1);
    L("Object=%p FindObjectsOfTypeAll(Type)=%p FindObjectsOfType(Type)=%p", (void*)kObj, (void*)mFindAllByType, (void*)mFindByType);

    Il2CppClass* kWaves = FindClass("Brutalist.Dungeon", "DungeonWaves");
    Il2CppClass* kRogue = FindClass("Brutalist.Dungeon", "DungeonRoguelike");
    Il2CppClass* kbvz = FindClass("", "bvz");
    Il2CppClass* kblq = FindClass("", "blq");
    Il2CppClass* kNet = FindClass("Brutalist.Net", "NetPlayer");
    Il2CppClass* kCam = FindClass("UnityEngine", "Camera");
    L("waves=%p rogue=%p bvz=%p blq=%p net=%p cam=%p", (void*)kWaves, (void*)kRogue, (void*)kbvz, (void*)kblq, (void*)kNet, (void*)kCam);

    for (auto& pr : std::vector<std::pair<const char*, Il2CppClass*>>{
             {"DungeonWaves", kWaves}, {"DungeonRoguelike", kRogue}, {"bvz", kbvz}, {"blq", kblq}, {"NetPlayer", kNet} }) {
        auto v = FindAll(pr.second, true);
        L("%s -> %zu objects", pr.first, v.size());
        for (size_t i = 0; i < v.size() && i < 6; ++i) L("   [%zu] %p %s", i, v[i], ClsName(v[i]).c_str());
        if (pr.second == kWaves && !v.empty()) {
            char* w = (char*)v[0];
            int round = 0, cap = 0, players = 0, queue = 0;
            float conc = 0, rate = 0, firstDelay = 0, intermission = 0, walk = 0, run = 0, sprint = 0;
            float regen = 0, rdelay = 0; unsigned char hr = 0, runwaves = 0;
            memcpy(&round, w + 0x114, 4); memcpy(&cap, w + 0x12C, 4); memcpy(&players, w + 0x118, 4);
            memcpy(&queue, w + 0x134, 4); memcpy(&conc, w + 0x130, 4); memcpy(&rate, w + 0x11C, 4);
            memcpy(&firstDelay, w + 0x120, 4); memcpy(&intermission, w + 0x124, 4);
            memcpy(&walk, w + 0x13C, 4); memcpy(&run, w + 0x140, 4); memcpy(&sprint, w + 0x144, 4);
            memcpy(&regen, w + 0x158, 4); memcpy(&rdelay, w + 0x154, 4);
            memcpy(&hr, w + 0x150, 1); memcpy(&runwaves, w + 0x110, 1);
            L("  WAVES runWaves=%d round=%d players=%d hardCap=%d concurrent=%.3f spawnRate/extra=%.3f firstDelay=%.2f intermission=%.2f",
              runwaves, round, players, cap, conc, rate, firstDelay, intermission);
            L("  WAVES walk=%.2f run=%.2f sprint=%.2f healthRegen=%d regenDelay=%.2f regenPerSec=%.3f queue=%d",
              walk, run, sprint, hr, rdelay, regen, queue);
        }
        if (pr.second == kRogue && !v.empty()) {
            char* r = (char*)v[0];
            int cards = 0; memcpy(&cards, r + 0x24, 4);
            void* offers = nullptr; memcpy(&offers, r + 0x68, 8);
            int on = 0; if (offers) memcpy(&on, (char*)offers + 0x18, 4);
            L("  ROGUE cards=%d offersCount=%d offers=%p", cards, on, offers);
        }
    }

    // camera
    auto cams = FindAll(kCam, true);
    L("Camera -> %zu", cams.size());

    // zombies via static list (ground truth compare)
    if (kbvz) {
        FieldInfo* fAll = FindField(kbvz, "All");
        void* all = nullptr; if (fAll) g_api.field_static_get_value(fAll, &all);
        int n = 0; if (all) memcpy(&n, (char*)all + 0x18, 4);
        L("bvz.All count=%d", n);
        for (int i = 0; i < n && i < 8; ++i) {
            void* arr = nullptr; memcpy(&arr, (char*)all + 0x10, 8);
            void* z = nullptr; if (arr) memcpy(&z, (char*)arr + 0x20 + (size_t)i * 8, 8);
            if (!z) continue;
            float hp = 0, maxhp = 0, scale = 0;
            memcpy(&hp, (char*)z + 0x78, 4); memcpy(&maxhp, (char*)z + 0x7C, 4);
            void* stats = nullptr; memcpy(&stats, (char*)z + 0x20, 8);
            float mspeed = 0; if (stats) memcpy(&mspeed, (char*)stats + 0x3C, 4);
            memcpy(&scale, (char*)z + 0x80, 4);
            L("  z[%d] %s hp=%.1f f7C=%.2f f80=%.2f stats=%s moveSpeed=%.2f",
              i, ClsName(z).c_str(), hp, maxhp, scale, ClsName(stats).c_str(), mspeed);
        }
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
