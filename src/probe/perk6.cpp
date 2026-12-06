#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <windows.h>

Il2CppApi g_api{};

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;

static void L(const char* fmt, ...) {
    if (!g_log) return;
    va_list a; va_start(a, fmt);
    vfprintf(g_log, fmt, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
}

template <typename T> static bool BindFn(T& fn, const char* name) {
    fn = (T)GetProcAddress(GetModuleHandleA("GameAssembly.dll"), name);
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("MISSING il2cpp_" #n); g_missing++; } } while (0)

bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(class_from_name); BIND(class_get_method_from_name); BIND(runtime_invoke);
    BIND(thread_attach); BIND(array_length); BIND(class_get_type); BIND(type_get_object);
    BIND(string_chars); BIND(object_get_class); BIND(class_get_name); BIND(field_static_get_value);
    BIND(class_get_field_from_name);
    return g_missing == 0;
}

static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** as = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; i++) {
        Il2CppClass* k = g_api.class_from_name(g_api.assembly_get_image(as[i]), ns, name);
        if (k) return k;
    }
    return nullptr;
}

static void* FindFirst(Il2CppClass* k) {
    Il2CppClass* oc = FindClass("UnityEngine", "Object");
    if (!oc || !k) return nullptr;
    const MethodInfo* m = g_api.class_get_method_from_name(oc, "FindObjectsOfTypeAll", 1);
    if (!m) return nullptr;
    Il2CppObject* t = g_api.type_get_object(g_api.class_get_type(k));
    if (!t) return nullptr;
    void* argv[1] = { t };
    Il2CppObject* e = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(m, nullptr, argv, &e);
    if (!r || g_api.array_length(r) <= 0) return nullptr;
    return *(void**)((char*)r + 0x20);
}

static const char* StrOf(void* s) {
    static char buf[128]; buf[0] = 0;
    if (!s) return buf;
    uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return buf;
    int i = 0; while (c[i] && i < 120) { buf[i] = (char)(c[i] < 128 ? c[i] : '?'); i++; }
    buf[i] = 0; return buf;
}

static int CallInt(const MethodInfo* m, void* self) {
    if (!m) return -1;
    Il2CppObject* e = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(m, self, nullptr, &e);
    if (!r) return -1;
    int v = 0; memcpy(&v, (char*)r + 0x10, 4);
    return v;
}

static void DumpOffers(Il2CppClass* kR, void* inst, const char* tag) {
    const MethodInfo* j = g_api.class_get_method_from_name(kR, "rhj", 0);
    if (!j) { L("%s: rhj missing", tag); return; }
    Il2CppObject* e = nullptr;
    Il2CppObject* lst = g_api.runtime_invoke(j, inst, nullptr, &e);
    if (!lst) { L("%s: rhj null exc=%p", tag, (void*)e); return; }
    Il2CppClass* ck = g_api.object_get_class(lst);
    void* items = *(void**)((char*)lst + 0x10);
    int cnt = items ? g_api.array_length((Il2CppObject*)items) : -1;
    L("%s: list=%p class=%s count=%d", tag, lst, ck ? g_api.class_get_name(ck) : "?", cnt);
    if (items && cnt > 0) {
        int shown = cnt < 4 ? cnt : 4;
        for (int i = 0; i < shown; i++) {
            void* card = *(void**)((char*)items + 0x20 + i * 8);
            L("   [%d] %p '%s'", i, card, card ? StrOf(*(void**)((char*)card + 0x10)) : "");
        }
    }
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH];
    wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perk6_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!g_log) return 0;
    L("bind=%d missing=%d", Il2CppBind() ? 1 : 0, g_missing);
    g_api.thread_attach(g_api.domain_get());

    Il2CppClass* kR = FindClass("Brutalist.Dungeon", "DungeonRoguelike");
    void* inst = FindFirst(kR);
    L("roguelike=%p inst=%p", (void*)kR, inst);
    if (!inst) { L("done"); fclose(g_log); FreeLibraryAndExitThread(g_self, 0); return 0; }

    const MethodInfo* rhk = g_api.class_get_method_from_name(kR, "rhk", 0);
    const MethodInfo* rhs = g_api.class_get_method_from_name(kR, "rhs", 0);
    const MethodInfo* pick = g_api.class_get_method_from_name(kR, "rhl", 1);
    L("rhk=%p rhs=%p pick=%p", (void*)rhk, (void*)rhs, (void*)pick);
    L("before: rhk=%d rhs=%d", CallInt(rhk, inst), CallInt(rhs, inst));
    DumpOffers(kR, inst, "offers0");

    for (int i = 0; i < 4; i++) {
        int idx = 0; void* argv[1] = { &idx };
        Il2CppObject* e = nullptr;
        g_api.runtime_invoke(pick, inst, argv, &e);
        Sleep(120);
        L("after pick#%d: rhk=%d rhs=%d exc=%p", i + 1, CallInt(rhk, inst), CallInt(rhs, inst), (void*)e);
    }
    DumpOffers(kR, inst, "offers1");
    L("done");
    fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
