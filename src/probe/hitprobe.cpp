// hitprobe: find the real zombie damage entry point.
// Swaps MethodInfo::methodPointer (first field) on candidate methods of the
// runtime zombie subclasses and logs every call with its arguments.
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <string>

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
    BIND(class_get_field_from_name); BIND(class_get_method_from_name);
    BIND(runtime_invoke); BIND(field_static_get_value); BIND(field_static_set_value);
    BIND(class_instance_size); BIND(class_get_fields); BIND(field_get_offset);
    BIND(method_get_name); BIND(method_get_param_count);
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
static const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, name, argc)) return m;
    return nullptr;
}

// ---------------------------------------------------------------- hook slots
struct Slot { const char* cls; const char* meth; int argc; const MethodInfo* mi; void* orig; long calls; };
static Slot g_s2[12];   // 2-parameter methods: (self, a0, a1)
static Slot g_s1[12];   // 1-parameter methods: (self, a0)

template <int I> static void Hook2(void* self, void* a0, void* a1, const MethodInfo* m) {
    Slot& s = g_s2[I];
    if (s.calls < 40) {
        float amt = -1.f;
        if (a0 && !IsBadReadPtr((char*)a0 + 0x10, 4)) amt = *(float*)((char*)a0 + 0x10);
        L("HIT2 %s.%s self=%p a0=%p a1=%p dmgAmt=%.2f", s.cls, s.meth, self, a0, a1, amt);
    }
    ++s.calls;
    ((void(*)(void*, void*, void*, const MethodInfo*))s.orig)(self, a0, a1, m);
}
template <int I> static void Hook1(void* self, void* a0, const MethodInfo* m) {
    Slot& s = g_s1[I];
    if (s.calls < 40) {
        float amt = -1.f;
        if (a0 && !IsBadReadPtr((char*)a0 + 0x10, 4)) amt = *(float*)((char*)a0 + 0x10);
        L("HIT1 %s.%s self=%p a0=%p dmgAmt=%.2f", s.cls, s.meth, self, a0, amt);
    }
    ++s.calls;
    ((void(*)(void*, void*, const MethodInfo*))s.orig)(self, a0, m);
}

#define H2_ENTRY(i) Hook2<i>
#define H1_ENTRY(i) Hook1<i>
typedef void (*F2)(void*, void*, void*, const MethodInfo*);
typedef void (*F1)(void*, void*, const MethodInfo*);
static F2 g_f2[12] = { H2_ENTRY(0), H2_ENTRY(1), H2_ENTRY(2), H2_ENTRY(3), H2_ENTRY(4), H2_ENTRY(5),
                       H2_ENTRY(6), H2_ENTRY(7), H2_ENTRY(8), H2_ENTRY(9), H2_ENTRY(10), H2_ENTRY(11) };
static F1 g_f1[12] = { H1_ENTRY(0), H1_ENTRY(1), H1_ENTRY(2), H1_ENTRY(3), H1_ENTRY(4), H1_ENTRY(5),
                       H1_ENTRY(6), H1_ENTRY(7), H1_ENTRY(8), H1_ENTRY(9), H1_ENTRY(10), H1_ENTRY(11) };

static int g_n2 = 0, g_n1 = 0;
static void Install2(const char* cls, const char* meth) {
    if (g_n2 >= 12) return;
    Il2CppClass* k = FindClass("", cls);
    if (!k) { L("class %s not found", cls); return; }
    const MethodInfo* mi = FindMethod(k, meth, 2);
    if (!mi) { L("method %s.%s(2) not found", cls, meth); return; }
    Slot& s = g_s2[g_n2];
    s.cls = cls; s.meth = meth; s.argc = 2; s.mi = mi; s.orig = *(void**)mi; s.calls = 0;
    void** slot = (void**)mi;
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) { L("VP fail for %s.%s", cls, meth); return; }
    *slot = (void*)g_f2[g_n2];
    VirtualProtect(slot, sizeof(void*), old, &old);
    FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void*));
    L("hooked %s.%s(2) mi=%p orig=%p", cls, meth, (void*)mi, s.orig);
    ++g_n2;
}
static void Install1(const char* cls, const char* meth) {
    if (g_n1 >= 12) return;
    Il2CppClass* k = FindClass("", cls);
    if (!k) { L("class %s not found", cls); return; }
    const MethodInfo* mi = FindMethod(k, meth, 1);
    if (!mi) { L("method %s.%s(1) not found", cls, meth); return; }
    Slot& s = g_s1[g_n1];
    s.cls = cls; s.meth = meth; s.argc = 1; s.mi = mi; s.orig = *(void**)mi; s.calls = 0;
    void** slot = (void**)mi;
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) { L("VP fail for %s.%s", cls, meth); return; }
    *slot = (void*)g_f1[g_n1];
    VirtualProtect(slot, sizeof(void*), old, &old);
    FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void*));
    L("hooked %s.%s(1) mi=%p orig=%p", cls, meth, (void*)mi, s.orig);
    ++g_n1;
}

static void UninstallAll() {
    for (int i = 0; i < g_n2; ++i) {
        void** slot = (void**)g_s2[i].mi; DWORD old = 0;
        VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
        *slot = g_s2[i].orig;
        VirtualProtect(slot, sizeof(void*), old, &old);
        FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void*));
    }
    for (int i = 0; i < g_n1; ++i) {
        void** slot = (void**)g_s1[i].mi; DWORD old = 0;
        VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
        *slot = g_s1[i].orig;
        VirtualProtect(slot, sizeof(void*), old, &old);
        FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void*));
    }
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH];
    wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\hitprobe_%lu.log", (unsigned long)GetTickCount());
    g_log = fopen(path, "w");
    if (!g_log) { FreeLibraryAndExitThread(g_self, 0); return 0; }
    if (!Il2CppBind()) { L("bind failed missing=%d", g_missing); }
    g_api.thread_attach(g_api.domain_get());

    // candidate damage callbacks on the runtime zombie subclasses
    Install2("blb", "pzn");
    Install2("bwl", "pzn");
    Install2("bwn", "pzn");
    Install2("blb", "pzk");
    Install1("blb", "pzm");
    Install1("blb", "dxa");
    Install1("blb", "pzv");
    Install1("blb", "pzl");
    Install1("bwm", "pzm");
    Install1("bwo", "pzm");
    Install1("bwk", "pzk");
    Install1("bwm", "pzk");
    L("install done: n2=%d n1=%d", g_n2, g_n1);

    for (int i = 0; i < 6000; ++i) {           // ~10 minutes
        Sleep(100);
        if ((i % 100) == 0) {
            long t2 = 0, t1 = 0;
            for (int k = 0; k < g_n2; ++k) t2 += g_s2[k].calls;
            for (int k = 0; k < g_n1; ++k) t1 += g_s1[k].calls;
            L("tick i=%d calls2=%ld calls1=%ld", i, t2, t1);
        }
    }
    UninstallAll();
    L("uninstalled, exiting");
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
