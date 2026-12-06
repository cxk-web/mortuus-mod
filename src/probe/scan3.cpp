// scan3: object-graph walk from known live objects to find DungeonWaves / DungeonRoguelike,
// log missing il2cpp binds, and test Object.GetType + FindObjectsOfType.
#include "il2cpp_api.h"
#include <stdio.h>
#include <string>
#include <vector>
#include <math.h>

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
    BIND(class_get_image); BIND(class_get_flags); BIND(class_instance_size);
    BIND(class_get_type_token); BIND(class_get_fields); BIND(class_get_methods);
    BIND(class_get_field_from_name); BIND(class_get_method_from_name);
    BIND(class_is_valuetype); BIND(class_is_enum); BIND(class_from_name);
    BIND(object_get_class); BIND(field_get_offset); BIND(field_get_name);
    BIND(field_get_type); BIND(field_get_flags); BIND(method_get_name);
    BIND(method_get_param_count); BIND(method_get_return_type);
    BIND(method_get_flags); BIND(method_is_instance);
    BIND(type_get_name); BIND(type_get_type); BIND(class_from_il2cpp_type);
    BIND(thread_attach); BIND(object_new); BIND(runtime_class_init);
    BIND(runtime_invoke); BIND(string_new); BIND(string_length); BIND(string_chars);
    BIND(gc_foreach_heap); BIND(field_static_get_value); BIND(field_static_set_value);
    BIND(array_length);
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
static FieldInfo* FindField(Il2CppClass* k, const char* name) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c)) {
        if (FieldInfo* f = g_api.class_get_field_from_name(c, name)) return f;
    }
    return nullptr;
}
static const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c)) {
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, name, argc)) return m;
    }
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
static int ListCount(void* l) { int n = 0; if (l) memcpy(&n, (char*)l + 0x18, 4); return n; }
static void* ListItem(void* l, int i) {
    void* arr = nullptr; memcpy(&arr, (char*)l + 0x10, 8);
    if (!arr) return nullptr;
    void* it = nullptr; memcpy(&it, (char*)arr + 0x20 + (size_t)i * 8, 8);
    return it;
}
static std::string StrOf(void* s) {
    if (!s) return "";
    int32_t len = 0; memcpy(&len, (char*)s + 0x10, 4);
    if (len < 0 || len > 200) return "<bad-len>";
    std::string out; out.resize(len);
    for (int i = 0; i < len; ++i) {
        uint16_t ch = 0; memcpy(&ch, (char*)s + 0x14 + i * 2, 2);
        out[i] = (ch < 128) ? (char)ch : '?';
    }
    return out;
}

// walk instance fields, print object refs
static void WalkFields(void* obj, const char* tag, int maxDepthPrint, bool onlyNamed) {
    if (!obj) return;
    Il2CppClass* k = g_api.object_get_class((Il2CppObject*)obj);
    L("%s instance=%p class=%s size=0x%x", tag, obj, ClsName(obj).c_str(), g_api.class_instance_size(k));
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c)) {
        std::vector<FieldInfo*> fl;
        void* it = nullptr;
        for (FieldInfo* fi = g_api.class_get_fields(c, &it); fi; fi = g_api.class_get_fields(c, &it)) fl.push_back(fi);
        for (FieldInfo* fi : fl) {
            const char* fname = g_api.field_get_name(fi);
            int32_t fl = g_api.field_get_flags(fi);
            size_t off = g_api.field_get_offset(fi);
            bool isStatic = (fl & 0x10) != 0;
            Il2CppClass* ft = g_api.class_from_il2cpp_type(g_api.field_get_type(fi));
            std::string tn = ft ? g_api.class_get_name(ft) : "?";
            if (!isStatic && off < 0x1000) {
                void* p = (char*)obj + off;
                bool looksObj = ft && !g_api.class_is_valuetype(ft) && !g_api.class_is_generic(ft);
                if (looksObj) {
                    void* ref = nullptr; memcpy(&ref, p, 8);
                    if (ref) {
                        std::string rn = ClsName(ref);
                        bool interesting = !onlyNamed || (fname[0] >= 'A' && fname[0] <= 'Z');
                        if (interesting) L("  %s = %p (%s)", fname, ref, rn.c_str());
                    }
                }
            }
        }
    }
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\scan3.log", "w");
    if (!g_log) return 1;
    L("== scan3 ==");
    Il2CppBind();
    L("missing binds: %d", g_missing);
    g_api.thread_attach(g_api.domain_get());

    Il2CppClass* kboj = FindClass("", "boj");
    Il2CppClass* kWaves = FindClass("Brutalist.Dungeon", "DungeonWaves");
    Il2CppClass* kbvz = FindClass("", "bvz");
    L("boj=%p waves=%p bvz=%p", (void*)kboj, (void*)kWaves, (void*)kbvz);

    if (kboj) {
        FieldInfo* fLive = FindField(kboj, "Living");
        void* living = nullptr; if (fLive) g_api.field_static_get_value(fLive, &living);
        L("boj.Living count=%d", ListCount(living));
        void* b = ListItem(living, 0);
        if (b) {
            L("boj[0]=%p class=%s", b, ClsName(b).c_str());
            void* w = nullptr; memcpy(&w, (char*)b + 0x138, 8);
            L("  boj[0]+0x138 = %p (%s)", w, ClsName(w).c_str());
            if (w && g_api.object_get_class((Il2CppObject*)w) == kWaves) {
                L("  => DungeonWaves FOUND via boj");
                int round = 0; memcpy(&round, (char*)w + 0x114, 4);
                int cap = 0; memcpy(&cap, (char*)w + 0x12C, 4);
                float conc = 0; memcpy(&conc, (char*)w + 0x130, 4);
                float rate = 0; memcpy(&rate, (char*)w + 0x11C, 4);
                float walk = 0, run = 0, sprint = 0;
                memcpy(&walk, (char*)w + 0x13C, 4);
                memcpy(&run, (char*)w + 0x140, 4);
                memcpy(&sprint, (char*)w + 0x144, 4);
                float regen = 0, rdelay = 0; unsigned char hr = 0;
                memcpy(&regen, (char*)w + 0x158, 4);
                memcpy(&rdelay, (char*)w + 0x154, 4);
                memcpy(&hr, (char*)w + 0x150, 1);
                L("  waves round=%d hardCap=%d concurrent=%.3f spawnRate/extra=%.3f walk=%.2f run=%.2f sprint=%.2f regen=%d delay=%.2f perSec=%.3f",
                  round, cap, conc, rate, walk, run, sprint, hr, rdelay, regen);
                WalkFields(w, "waves", 0, true);
            }
        }
    }

    // zombies
    if (kbvz) {
        FieldInfo* fAll = FindField(kbvz, "All");
        void* all = nullptr; if (fAll) g_api.field_static_get_value(fAll, &all);
        L("bvz.All count=%d", ListCount(all));
        for (int i = 0; i < ListCount(all) && i < 4; ++i) {
            void* z = ListItem(all, i);
            L("z[%d]=%p class=%s", i, z, ClsName(z).c_str());
            if (i == 0 && z) WalkFields(z, "zombie", 0, true);
        }
    }
    L("== scan3 done ==");
    fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h; DisableThreadLibraryCalls(h);
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
