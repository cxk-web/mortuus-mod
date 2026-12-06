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
struct V3 { float x, y, z; };

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH]; wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\camrot_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!Il2CppBind()) { L("bind failed missing=%d", g_missing); return 1; }
    g_api.thread_attach(g_api.domain_get());
    L("bind ok");

    Il2CppClass* cCam = FindClass("UnityEngine", "Camera");
    Il2CppClass* cComp = FindClass("UnityEngine", "Component");
    Il2CppClass* cTr = FindClass("UnityEngine", "Transform");
    L("Camera=%p Component=%p Transform=%p", (void*)cCam, (void*)cComp, (void*)cTr);
    if (!cCam || !cComp || !cTr) return 1;

    const MethodInfo* mMain = g_api.class_get_method_from_name(cCam, "get_main", 0);
    const MethodInfo* mGetTr = g_api.class_get_method_from_name(cComp, "get_transform", 0);
    const MethodInfo* mFwd = g_api.class_get_method_from_name(cTr, "get_forward", 0);
    const MethodInfo* mPos = g_api.class_get_method_from_name(cTr, "get_position", 0);
    L("get_main=%p get_transform=%p get_forward=%p get_position=%p",
      (void*)mMain, (void*)mGetTr, (void*)mFwd, (void*)mPos);
    if (!mMain || !mGetTr || !mFwd) return 1;

    void* camObj = nullptr;
    V3 prev{ 0, 0, 0 };
    for (int i = 0; i < 14; i++) {
        Il2CppObject* exc = nullptr;
        if (!camObj) {
            Il2CppObject* r = g_api.runtime_invoke(mMain, nullptr, nullptr, &exc);
            camObj = r;
            L("Camera.main -> %p exc=%p", (void*)r, (void*)exc);
        }
        V3 f{ 0, 0, 0 }, p{ 0, 0, 0 };
        if (camObj) {
            Il2CppObject* e2 = nullptr;
            Il2CppObject* tr = g_api.runtime_invoke(mGetTr, camObj, nullptr, &e2);
            if (tr) {
                Il2CppObject* e3 = nullptr;
                Il2CppObject* rf = g_api.runtime_invoke(mFwd, tr, nullptr, &e3);
                if (rf) memcpy(&f, (char*)rf + 0x10, 12);
                if (mPos) { Il2CppObject* e4 = nullptr; Il2CppObject* rp = g_api.runtime_invoke(mPos, tr, nullptr, &e4);
                            if (rp) memcpy(&p, (char*)rp + 0x10, 12); }
            }
        }
        float d = (i ? (f.x - prev.x) * (f.x - prev.x) + (f.y - prev.y) * (f.y - prev.y) + (f.z - prev.z) * (f.z - prev.z) : 0.f);
        L("i=%d fwd=(%.4f,%.4f,%.4f) pos=(%.2f,%.2f,%.2f) d2=%.6f", i, f.x, f.y, f.z, p.x, p.y, p.z, d);
        prev = f;
        Sleep(1000);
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
