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
    BIND(thread_attach); BIND(field_static_get_value); BIND(object_get_class);
    BIND(class_get_fields); BIND(field_get_offset); BIND(field_get_name);
    BIND(array_length);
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
    FieldInfo* f = nullptr;
    void* it = nullptr; int i = 0;
    while ((f = (FieldInfo*)g_api.class_get_fields(c, &it))) {
        const char* nm = g_api.field_get_name(f);
        if (nm && strcmp(nm, fname) == 0) {
            void* v = nullptr;
            g_api.field_static_get_value(f, &v);
            return v;
        }
        i++;
    }
    return nullptr;
}
static int Listsize(void* list) {
    if (!list) return -1;
    void* items = *(void**)((char*)list + 0x10);
    if (!items) return -1;
    return g_api.array_length((Il2CppObject*)items);
}
static void* ListItem(void* list, int i) {
    if (!list) return nullptr;
    void* items = *(void**)((char*)list + 0x10);
    if (!items) return nullptr;
    return *(void**)((char*)items + 0x20 + 8 * i);
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH]; wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\devtest_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!Il2CppBind()) { L("bind failed missing=%d", g_missing); return 1; }
    g_api.thread_attach(g_api.domain_get());
    L("bind ok");

    Il2CppClass* cDev = FindClass("Brutalist.Dungeon", "DevCheats");
    Il2CppClass* cNP = FindClass("Brutalist.Net", "NetPlayer");
    L("DevCheats=%p NetPlayer=%p", (void*)cDev, (void*)cNP);
    if (!cDev) return 1;

    void* all = ReadStaticObj(cNP, "All");
    int n = Listsize(all);
    L("NetPlayer.All n=%d", n);
    void* np = (n > 0) ? ListItem(all, 0) : nullptr;
    L("np=%p", np);
    if (np) L("points before=%d kills=%d", *(int*)((char*)np + 0xAC), *(int*)((char*)np + 0xA4));

    const MethodInfo* mAdd = g_api.class_get_method_from_name(cDev, "AddPoints", 1);
    const MethodInfo* mSet = g_api.class_get_method_from_name(cDev, "SetPoints", 1);
    const MethodInfo* mPerks = g_api.class_get_method_from_name(cDev, "GiveAllPerks", 0);
    const MethodInfo* mKill = g_api.class_get_method_from_name(cDev, "KillAllZombies", 0);
    L("methods: AddPoints=%p SetPoints=%p GiveAllPerks=%p KillAllZombies=%p",
      (void*)mAdd, (void*)mSet, (void*)mPerks, (void*)mKill);

    if (mAdd && np) {
        int v = 5000; void* a[1]; a[0] = &v; Il2CppObject* e = nullptr;
        Il2CppObject* r = g_api.runtime_invoke(mAdd, nullptr, a, &e);
        L("AddPoints(5000) -> r=%p exc=%p points now=%d", (void*)r, (void*)e, *(int*)((char*)np + 0xAC));
    }
    if (mSet && np) {
        int v = 4321; void* a[1]; a[0] = &v; Il2CppObject* e = nullptr;
        g_api.runtime_invoke(mSet, nullptr, a, &e);
        L("SetPoints(4321) exc=%p points now=%d", (void*)e, *(int*)((char*)np + 0xAC));
    }
    if (mPerks) {
        Il2CppObject* e = nullptr;
        g_api.runtime_invoke(mPerks, nullptr, nullptr, &e);
        L("GiveAllPerks() exc=%p", (void*)e);
    }
    if (mKill) {
        Il2CppObject* e = nullptr;
        Il2CppObject* r = g_api.runtime_invoke(mKill, nullptr, nullptr, &e);
        int rv = r ? *(int*)((char*)r + 0x10) : -1;
        L("KillAllZombies() -> %d exc=%p", rv, (void*)e);
    }
    Sleep(1500);
    Il2CppClass* cZ = FindClass("", "bvz");
    L("bvz=%p", (void*)cZ);
    if (cZ) { void* zl = ReadStaticObj(cZ, "All"); L("bvz.All n=%d", Listsize(zl)); }
    L("done");
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
