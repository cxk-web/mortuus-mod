#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>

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
    BIND(class_from_name); BIND(class_get_method_from_name); BIND(runtime_invoke);
    BIND(thread_attach); BIND(field_static_get_value); BIND(class_get_fields);
    BIND(field_get_offset); BIND(field_get_name); BIND(field_get_type);
    BIND(type_get_name); BIND(array_length);
    return g_missing == 0;
}
static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i)
        if (Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name)) return c;
    return nullptr;
}
static void* ReadStaticObj(Il2CppClass* c, const char* fname) {
    FieldInfo* f = nullptr; void* it = nullptr;
    while ((f = (FieldInfo*)g_api.class_get_fields(c, &it))) {
        const char* nm = g_api.field_get_name(f);
        if (nm && strcmp(nm, fname) == 0) { void* v = nullptr; g_api.field_static_get_value(f, &v); return v; }
    }
    return nullptr;
}
static int ListSize(void* list) {
    if (!list) return -1;
    void* items = *(void**)((char*)list + 0x10);
    if (!items) return -1;
    return g_api.array_length((Il2CppObject*)items);
}
static void* ListItem(void* list, int i) {
    void* items = *(void**)((char*)list + 0x10);
    return *(void**)((char*)items + 0x20 + 8 * i);
}
static void DumpInts(const char* label, Il2CppClass* c, void* obj) {
    if (!c || !obj) { L("%s: null (class=%p obj=%p)", label, (void*)c, (void*)obj); return; }
    L("--- %s obj=%p ---", label, obj);
    FieldInfo* f = nullptr; void* it = nullptr;
    while ((f = (FieldInfo*)g_api.class_get_fields(c, &it))) {
        Il2CppType* t = (Il2CppType*)g_api.field_get_type(f);
        const char* tn = t ? g_api.type_get_name(t) : "?";
        const char* fn = g_api.field_get_name(f);
        size_t off = g_api.field_get_offset(f);
        if (!tn || !fn) continue;
        if (strcmp(tn, "System.Int32") == 0 && off >= 0x10 && off < 0x400) {
            int v = *(int*)((char*)obj + off);
            L("  +0x%03zX %-24s = %d", off, fn, v);
        } else if (strcmp(tn, "System.Single") == 0 && off >= 0x10 && off < 0x400) {
            float v = *(float*)((char*)obj + off);
            L("  +0x%03zX %-24s = %.2f", off, fn, v);
        }
    }
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH]; wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\dumpints_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!Il2CppBind()) { L("bind failed missing=%d", g_missing); return 1; }
    g_api.thread_attach(g_api.domain_get());
    L("bind ok");

    Il2CppClass* cBlq = FindClass("", "blq");
    Il2CppClass* cWaves = FindClass("Brutalist.Dungeon", "DungeonWaves");
    L("blq=%p DungeonWaves=%p", (void*)cBlq, (void*)cWaves);

    if (cBlq) {
        void* all = ReadStaticObj(cBlq, "All");
        int n = ListSize(all);
        L("blq.All n=%d", n);
        if (n > 0) DumpInts("blq[0]", cBlq, ListItem(all, 0));
    }
    if (cWaves) {
        const MethodInfo* mf = g_api.class_get_method_from_name(cWaves, "FindObjectOfType", 0);
        L("waves FindObjectOfType=%p", (void*)mf);
    }
    L("done");
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
