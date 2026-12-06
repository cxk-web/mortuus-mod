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
    BIND(thread_attach);
    return g_missing == 0;
}
static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i)
        if (Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name)) return c;
    return nullptr;
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH]; wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\cursor_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!Il2CppBind()) { L("bind failed missing=%d", g_missing); return 1; }
    g_api.thread_attach(g_api.domain_get());
    L("bind ok");

    Il2CppClass* cCur = FindClass("UnityEngine", "Cursor");
    L("Cursor class=%p", (void*)cCur);
    if (!cCur) { L("no Cursor class"); return 1; }
    const MethodInfo* gLock = g_api.class_get_method_from_name(cCur, "get_lockState", 0);
    const MethodInfo* sLock = g_api.class_get_method_from_name(cCur, "set_lockState", 1);
    const MethodInfo* gVis  = g_api.class_get_method_from_name(cCur, "get_visible", 0);
    const MethodInfo* sVis  = g_api.class_get_method_from_name(cCur, "set_visible", 1);
    L("get_lockState=%p set_lockState=%p get_visible=%p set_visible=%p",
      (void*)gLock, (void*)sLock, (void*)gVis, (void*)sVis);

    for (int i = 0; i < 8; i++) {
        int lockState = -999, vis = -999;
        if (gLock) { Il2CppObject* e = nullptr; Il2CppObject* r = g_api.runtime_invoke(gLock, nullptr, nullptr, &e);
                     L("lock invoke r=%p exc=%p", (void*)r, (void*)e);
                     if (r) lockState = *(int*)((char*)r + 0x10); }
        if (gVis)  { Il2CppObject* e = nullptr; Il2CppObject* r = g_api.runtime_invoke(gVis, nullptr, nullptr, &e);
                     if (r) vis = *(unsigned char*)((char*)r + 0x10); }
        L("cursor lockState=%d visible=%d", lockState, vis);
        if (i == 2) {
            if (sLock) { int one = 1; void* a[1]; a[0] = &one; Il2CppObject* e = nullptr;
                g_api.runtime_invoke(sLock, nullptr, a, &e); L("set_lockState(1) called"); }
            if (sVis) { unsigned char z = 0; void* a[1]; a[0] = &z; Il2CppObject* e = nullptr;
                g_api.runtime_invoke(sVis, nullptr, a, &e); L("set_visible(false) called"); }
        }
        Sleep(900);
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
