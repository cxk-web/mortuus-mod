#include "il2cpp_api.h"
#include <stdio.h>

Il2CppApi g_api{};
static HMODULE g_self = nullptr;
template <typename T> static bool BindFn(T& fn, const char* name) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    fn = ga ? (T)GetProcAddress(ga, name) : nullptr;
    return fn != nullptr;
}
#define BIND(n) do { BindFn(g_api.n, "il2cpp_" #n); } while (0)
bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(class_from_name); BIND(class_get_method_from_name); BIND(runtime_invoke); BIND(thread_attach);
    return true;
}
static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i)
        if (Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name)) return c;
    return nullptr;
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH]; wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\setnone_%p.log", (void*)g_self);
    FILE* f = fopen(path, "w");
    Il2CppBind();
    g_api.thread_attach(g_api.domain_get());
    Il2CppClass* c = FindClass("UnityEngine", "Cursor");
    if (!c) { fprintf(f, "no Cursor\n"); fclose(f); FreeLibraryAndExitThread(g_self, 0); return 0; }
    const MethodInfo* sLock = g_api.class_get_method_from_name(c, "set_lockState", 1);
    const MethodInfo* sVis = g_api.class_get_method_from_name(c, "set_visible", 1);
    const MethodInfo* gLock = g_api.class_get_method_from_name(c, "get_lockState", 0);
    fprintf(f, "sLock=%p sVis=%p gLock=%p\n", (void*)sLock, (void*)sVis, (void*)gLock);
    int zero = 0; void* a[1]; a[0] = &zero; Il2CppObject* e = nullptr;
    g_api.runtime_invoke(sLock, nullptr, a, &e);
    unsigned char one = 1; void* b[1]; b[0] = &one; Il2CppObject* e2 = nullptr;
    g_api.runtime_invoke(sVis, nullptr, b, &e2);
    Sleep(300);
    Il2CppObject* e3 = nullptr; Il2CppObject* r = g_api.runtime_invoke(gLock, nullptr, nullptr, &e3);
    int st = r ? *(int*)((char*)r + 0x10) : -1;
    fprintf(f, "set None+visible, readback lockState=%d\n", st);
    fclose(f);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
