#include "il2cpp_api.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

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
    ok &= BIND(class_get_field_from_name); ok &= BIND(class_get_method_from_name);
    ok &= BIND(field_static_get_value);
    ok &= BIND(runtime_invoke); ok &= BIND(thread_attach);
    return ok;
}

static void L(const char* fmt, ...) {
    char b[2048]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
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
static FieldInfo* FF(Il2CppClass* k, const char* nm) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (FieldInfo* f = g_api.class_get_field_from_name(c, nm)) return f;
    return nullptr;
}

static void** g_slot = nullptr;
static void* g_orig = nullptr;
static volatile LONG g_done = 0;

static Il2CppClass *cXl = nullptr, *cCjy = nullptr, *cCdv = nullptr;
static const MethodInfo *mJix = nullptr, *mJkr = nullptr, *mJko = nullptr, *mBatz = nullptr, *mBawn = nullptr, *mYni = nullptr;
static FieldInfo *fCbfj = nullptr;

typedef void(__cdecl* FnYni)(void*, void*, const MethodInfo*);
static FnYni g_tramp = nullptr;
static float g_testMul = 1.f;
static void __cdecl TestHookYni(void* self, void* info, const MethodInfo* mi) {
    if (g_testMul <= 0.0005f) return;
    unsigned char tmp[72];
    memcpy(tmp, info, 72);
    float amt = 0.f; memcpy(&amt, tmp, 4);
    amt *= g_testMul;
    memcpy(tmp, &amt, 4);
    g_tramp(self, tmp, mi);
}

static void __cdecl HookUpdate(void* self, const MethodInfo* mi) {
    typedef void(__cdecl* fn_t)(void*, const MethodInfo*);
    if (g_orig) ((fn_t)g_orig)(self, mi);
    if (InterlockedCompareExchange(&g_done, 1, 0) != 0) return;

    // 1. Test xl.jkr() instant ammo refill
    Il2CppObject* e = nullptr;
    void* fh = mJix ? (void*)g_api.runtime_invoke(mJix, nullptr, nullptr, &e) : nullptr;
    void* w = (fh && !IsBadReadPtr(fh, 0x30)) ? *(void**)((char*)fh + 0x20) : nullptr;
    if (w && !IsBadReadPtr(w, 0x180)) {
        int origMag = *(int*)((char*)w + 0x16C);
        int origRes = *(int*)((char*)w + 0x170);
        int maxMag = -1, maxRes = -1;
        if (mBatz) { Il2CppObject* r = g_api.runtime_invoke(mBatz, w, nullptr, &e); if (!e && r) maxMag = *(int*)((char*)r + 0x10); }
        if (mJko) { void* av[1] = { w }; Il2CppObject* r = g_api.runtime_invoke(mJko, nullptr, av, &e); if (!e && r) maxRes = *(int*)((char*)r + 0x10); }
        // Reduce ammo temporarily and test xl.jkr()
        *(int*)((char*)w + 0x16C) = 1;
        *(int*)((char*)w + 0x170) = 3;
        e = nullptr;
        g_api.runtime_invoke(mJkr, fh, nullptr, &e);
        int newMag = *(int*)((char*)w + 0x16C);
        int newRes = *(int*)((char*)w + 0x170);
        L("[REFILL] fh=%p w=%p orig=(%d,%d) caps=(%d,%d) after_jkr=(%d,%d) exc=%p",
          fh, w, origMag, origRes, maxMag, maxRes, newMag, newRes, (void*)e);
    } else {
        L("[REFILL] fh=%p w=%p (unavailable)", fh, w);
    }

    // 2. Verify cdv.yni prologue & enemy damage scaling (0.00x, 0.50x, 2.00x)
    void* cdv = nullptr;
    if (fCbfj) g_api.field_static_get_value(fCbfj, &cdv);
    unsigned char* fn = mYni ? *(unsigned char**)mYni : nullptr;
    if (fn && cdv && !IsBadReadPtr(fn, 16) && !IsBadReadPtr(cdv, 0x88)) {
        bool proOk = ((fn[0] == 0x48 || fn[0] == 0xC3) && fn[1] == 0x89 && fn[5] == 0x57 && fn[6] == 0x48 && fn[7] == 0x81 && fn[8] == 0xEC);
        L("[YNI_PROLOGUE] fn=%p bytes=%02x %02x %02x %02x %02x %02x %02x %02x %02x ok=%d",
          (void*)fn, fn[0], fn[1], fn[2], fn[3], fn[4], fn[5], fn[6], fn[7], fn[8], proOk ? 1 : 0);
        if (proOk) {
            unsigned char* cave = (unsigned char*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            if (cave) {
                memcpy(cave, fn, 13);
                cave[0] = 0x48; // restore original REX.W prefix in local trampoline copy for test
                uint64_t retA = (uint64_t)(fn + 13);
                cave[13] = 0x48; cave[14] = 0xB8; memcpy(cave + 15, &retA, 8);
                cave[23] = 0xFF; cave[24] = 0xE0;
                FlushInstructionCache(GetCurrentProcess(), cave, 25);
                g_tramp = (FnYni)cave;

                float origHp = *(float*)((char*)cdv + 0x58);
                float maxHp  = *(float*)((char*)cdv + 0x20);
                unsigned char origInv = *(unsigned char*)((char*)cdv + 0x48);
                float origGrace = *(float*)((char*)cdv + 0x80);
                *(unsigned char*)((char*)cdv + 0x48) = 0;

                auto testDmg = [&](float mul, float baseAmt) -> float {
                    *(float*)((char*)cdv + 0x58) = maxHp;
                    *(float*)((char*)cdv + 0x80) = 0.f;
                    unsigned char dmg[72]{};
                    memcpy(dmg, &baseAmt, 4);
                    g_testMul = mul;
                    TestHookYni(cdv, dmg, mYni);
                    return maxHp - *(float*)((char*)cdv + 0x58);
                };
                float d0  = testDmg(0.0f, 10.f);
                float d05 = testDmg(0.5f, 10.f);
                float d20 = testDmg(2.0f, 10.f);
                *(float*)((char*)cdv + 0x58) = origHp;
                *(unsigned char*)((char*)cdv + 0x48) = origInv;
                *(float*)((char*)cdv + 0x80) = origGrace;
                VirtualFree(cave, 0, MEM_RELEASE);
                L("[ENEMY_DMG_SCALE] base=10.0 -> 0.00x=%.1f 0.50x=%.1f 2.00x=%.1f (restored hp=%.1f)", d0, d05, d20, origHp);
            }
        }
    }

    if (g_slot && g_orig) *g_slot = g_orig;
    InterlockedExchange(&g_done, 2);
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("C:\\Users\\cxk\\Desktop\\mortuus\\out\\verify_v33_20261205.log", "w");
    L("=== verify_v33_20261205 ===");
    if (!Il2CppBind()) { L("Il2CppBind failed"); goto bye; }
    g_api.thread_attach(g_api.domain_get());
    cXl = FC("", "xl");
    cCjy = FC("ProceduralGuns", "cjy"); if (!cCjy) cCjy = FC("", "cjy");
    cCdv = FC("", "cdv");
    if (cXl) { mJix = FM(cXl, "jix", 0); mJkr = FM(cXl, "jkr", 0); mJko = FM(cXl, "jko", 1); }
    if (cCjy) { mBatz = FM(cCjy, "batz", 0); mBawn = FM(cCjy, "bawn", 2); }
    if (cCdv) { fCbfj = FF(cCdv, "<cbfj>k__BackingField"); mYni = FM(cCdv, "yni", 1); }
    L("[RESOLVE] xl=%p(jix=%p,jkr=%p,jko=%p) cjy=%p(batz=%p,bawn=%p) cdv=%p(yni=%p)",
      (void*)cXl, (void*)mJix, (void*)mJkr, (void*)mJko, (void*)cCjy, (void*)mBatz, (void*)mBawn, (void*)cCdv, (void*)mYni);
    {
        Il2CppClass* cInter = FC("Brutalist.Interaction", "Interactor");
        const MethodInfo* mUpd = cInter ? FM(cInter, "Update", 0) : nullptr;
        if (!mUpd) goto bye;
        g_slot = (void**)mUpd;
        g_orig = *g_slot;
        DWORD oldp = 0; VirtualProtect(g_slot, sizeof(void*), PAGE_READWRITE, &oldp);
        *g_slot = (void*)&HookUpdate;
        for (int i = 0; i < 60 && g_done < 2; ++i) Sleep(50);
        if (g_done < 2) { *g_slot = g_orig; L("[TIMEOUT]"); }
    }
bye:
    if (g_log) { fclose(g_log); g_log = nullptr; }
    Sleep(100);
    FreeLibraryAndExitThread(g_self, 0);
}

BOOL APIENTRY DllMain(HMODULE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
