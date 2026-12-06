#include "il2cpp_api.h"
#include <math.h>
#include <stdio.h>

Il2CppApi g_api{};
static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;

static HMODULE Asm() { return GetModuleHandleA("GameAssembly.dll"); }
template <typename T> static bool BindFn(T& fn, const char* n) { fn = (T)(void*)GetProcAddress(Asm(), n); return fn != nullptr; }
#define BIND(n) BindFn(g_api.n, "il2cpp_" #n)

bool Il2CppBind() {
    if (!Asm()) return false;
    bool ok = true;
    ok &= BIND(domain_get); ok &= BIND(domain_get_assemblies); ok &= BIND(assembly_get_image);
    ok &= BIND(class_from_name); ok &= BIND(class_get_parent);
    ok &= BIND(class_get_method_from_name); ok &= BIND(runtime_invoke); ok &= BIND(thread_attach);
    return ok;
}
static void L(const char* fmt, ...) {
    char b[1024]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
    if (g_log) { fprintf(g_log, "%s\n", b); fflush(g_log); }
}
static Il2CppClass* FC(const char* ns, const char* nm) {
    size_t n = 0; const Il2CppAssembly** a = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i)
        if (Il2CppClass* k = g_api.class_from_name(g_api.assembly_get_image(a[i]), ns, nm)) return k;
    return nullptr;
}
static const MethodInfo* FM(Il2CppClass* k, const char* nm, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, nm, argc)) return m;
    return nullptr;
}
struct V3 { float x, y, z; };
static void** g_slot = nullptr;
static void* g_orig = nullptr;
static volatile LONG g_frame = 0;
static volatile LONG g_done = 0;
static void* g_ca = nullptr;
static float g_sDef=0, g_sMin=0, g_sMax=0, g_sSharp=0, g_sFx=0, g_sFy=0;
static int g_sObsMask = 0;
static unsigned char g_sBcko=0;

static void __cdecl HookTick(void* self, const MethodInfo* mi) {
    if (g_orig) ((void(__cdecl*)(void*, const MethodInfo*))g_orig)(self, mi);
    if (g_done) return;
    LONG f = InterlockedIncrement(&g_frame);
    void* ca = *(void**)((char*)self + 0x28);
    void* ucam = ca ? *(void**)((char*)ca + 0x20) : nullptr;
    if (!ca || !ucam) return;
    if (f == 1) {
        g_ca = ca;
        g_sDef = *(float*)((char*)ca + 0x34); g_sMin = *(float*)((char*)ca + 0x38); g_sMax = *(float*)((char*)ca + 0x3C);
        g_sSharp = *(float*)((char*)ca + 0x44); g_sFx = *(float*)((char*)ca + 0x28); g_sFy = *(float*)((char*)ca + 0x2C);
        g_sObsMask = *(int*)((char*)ca + 0x68);
        g_sBcko = *(unsigned char*)((char*)ca + 0xA0);
        L("[SAVE] def=%.2f min=%.2f max=%.2f sharp=%.2f frm=(%.2f,%.2f) obsMask=0x%x bcko=%d", g_sDef, g_sMin, g_sMax, g_sSharp, g_sFx, g_sFy, g_sObsMask, (int)g_sBcko);
    }
    if (f >= 1 && f <= 12) {
        *(float*)((char*)ca + 0x38) = 0.5f;
        *(float*)((char*)ca + 0x3C) = 15.0f;
        *(float*)((char*)ca + 0x34) = 3.8f;
        *(float*)((char*)ca + 0x44) = 18.0f;
        *(int*)((char*)ca + 0x68) = (f <= 6) ? 1 : 0; // test layer 0 (Default) vs 0 (none)
        *(unsigned char*)((char*)ca + 0xA0) = 0;
        *(float*)((char*)ca + 0x9C) = 3.8f;
        *(float*)((char*)ca + 0x28) = 0.45f;
        *(float*)((char*)ca + 0x2C) = 0.16f;
    }
    if (f == 1 || f == 6 || f == 12) {
        Il2CppClass* cComp = FC("UnityEngine", "Component");
        Il2CppClass* cTr = FC("UnityEngine", "Transform");
        const MethodInfo* mGetTr = cComp ? FM(cComp, "get_transform", 0) : nullptr;
        const MethodInfo* mGetPos = cTr ? FM(cTr, "get_position", 0) : nullptr;
        Il2CppObject* e = nullptr;
        Il2CppObject* btr = mGetTr ? g_api.runtime_invoke(mGetTr, self, nullptr, &e) : nullptr;
        Il2CppObject* ctr = mGetTr ? g_api.runtime_invoke(mGetTr, ucam, nullptr, &e) : nullptr;
        V3 pb{}, pc{};
        if (btr && mGetPos) { Il2CppObject* r = g_api.runtime_invoke(mGetPos, btr, nullptr, &e); if (r) pb = *(V3*)((char*)r + 0x10); }
        if (ctr && mGetPos) { Il2CppObject* r = g_api.runtime_invoke(mGetPos, ctr, nullptr, &e); if (r) pc = *(V3*)((char*)r + 0x10); }
        float hdist = sqrtf((pc.x-pb.x)*(pc.x-pb.x) + (pc.z-pb.z)*(pc.z-pb.z));
        L("[F%02ld mask=%d] bz=(%.2f,%.2f,%.2f) cam=(%.2f,%.2f,%.2f) hdist=%.2f cur=%.2f tgt=%.2f bcko=%d",
          f, *(int*)((char*)ca + 0x68), pb.x, pb.y, pb.z, pc.x, pc.y, pc.z, hdist, *(float*)((char*)ca + 0xA4), *(float*)((char*)ca + 0x9C), (int)*(unsigned char*)((char*)ca + 0xA0));
    }
    if (f >= 13) {
        *(float*)((char*)ca + 0x38) = g_sMin; *(float*)((char*)ca + 0x3C) = g_sMax;
        *(float*)((char*)ca + 0x34) = g_sDef; *(float*)((char*)ca + 0x44) = g_sSharp;
        *(int*)((char*)ca + 0x68) = g_sObsMask;
        *(unsigned char*)((char*)ca + 0xA0) = g_sBcko;
        *(float*)((char*)ca + 0x9C) = g_sDef; *(float*)((char*)ca + 0xA4) = g_sDef;
        *(float*)((char*)ca + 0x28) = g_sFx; *(float*)((char*)ca + 0x2C) = g_sFy;
        L("[RESTORE] ok");
        InterlockedExchange(&g_done, 1);
    }
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("C:\\Users\\cxk\\Desktop\\mortuus\\out\\verify_tp_cam.log", "w");
    if (!Il2CppBind()) goto bye;
    g_api.thread_attach(g_api.domain_get());
    {
        Il2CppClass* cBz = FC("", "bz");
        const MethodInfo* mUpd = cBz ? FM(cBz, "Update", 0) : nullptr;
        if (mUpd) {
            g_slot = (void**)mUpd; g_orig = *g_slot;
            DWORD old = 0; VirtualProtect(g_slot, 8, PAGE_READWRITE, &old); *g_slot = (void*)&HookTick; VirtualProtect(g_slot, 8, old, &old);
            for (int i = 0; i < 150 && !g_done; ++i) Sleep(20);
            VirtualProtect(g_slot, 8, PAGE_READWRITE, &old); *g_slot = g_orig; VirtualProtect(g_slot, 8, old, &old);
            Sleep(60);
        }
    }
bye:
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL APIENTRY DllMain(HMODULE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
