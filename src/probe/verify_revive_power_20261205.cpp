#include "il2cpp_api.h"
#include <stdio.h>
#include <string.h>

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
    ok &= BIND(field_static_get_value); ok &= BIND(field_static_set_value);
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

static Il2CppClass *cBnm = nullptr, *cBbx = nullptr, *cBsk = nullptr, *cCdv = nullptr;
static const MethodInfo *mRaf = nullptr, *mRaj = nullptr, *mRag = nullptr, *mLqz = nullptr;
static const MethodInfo *mSvv = nullptr, *mSww = nullptr, *mYnl = nullptr, *mRev = nullptr, *mHeal = nullptr;
static FieldInfo *fBuvr = nullptr, *fCbfj = nullptr;

static int GetBool(const MethodInfo* m) {
    if (!m) return -1;
    Il2CppObject* e = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(m, nullptr, nullptr, &e);
    return (!e && r) ? (int)(*(unsigned char*)((char*)r + 0x10)) : -2;
}

static void __cdecl HookUpdate(void* self, const MethodInfo* mi) {
    typedef void(__cdecl* fn_t)(void*, const MethodInfo*);
    if (g_orig) ((fn_t)g_orig)(self, mi);
    if (InterlockedCompareExchange(&g_done, 1, 0) != 0) return;

    // 1. Power On test
    int powBefore = GetBool(mRaf);
    Il2CppObject *excNet = nullptr, *excPow = nullptr;
    int netRpc = 0;
    if (mLqz) {
        Il2CppObject* r = g_api.runtime_invoke(mLqz, nullptr, nullptr, &excNet);
        if (!excNet && r) netRpc = (int)(*(unsigned char*)((char*)r + 0x10));
    }
    if (!netRpc && mRaj) {
        g_api.runtime_invoke(mRaj, nullptr, nullptr, &excPow);
    }
    int powAfter = GetBool(mRaf);
    L("[POWER] bnm.raf %d -> %d netRpc=%d exc=(%p,%p)", powBefore, powAfter, netRpc, (void*)excNet, (void*)excPow);
    // Restore power boolean if originally off so we don't spoil player's current match
    if (powBefore == 0 && mRag) {
        unsigned char off = 0; void* av[1] = { &off }; Il2CppObject* er = nullptr;
        g_api.runtime_invoke(mRag, nullptr, av, &er);
        L("[POWER_RESTORE] bnm.rag(0) -> raf=%d exc=%p", GetBool(mRaf), (void*)er);
    }

    // 2. Revive & Full Heal test
    void* cdv = nullptr;
    if (fCbfj) g_api.field_static_get_value(fCbfj, &cdv);
    void* bsk = nullptr;
    if (fBuvr) g_api.field_static_get_value(fBuvr, &bsk);
    int life0 = GetBool(mSvv);
    if (cdv && !IsBadReadPtr(cdv, 0x88)) {
        float maxHp = *(float*)((char*)cdv + 0x20);
        float origHp = *(float*)((char*)cdv + 0x58);
        unsigned char origDead = *(unsigned char*)((char*)cdv + 0x5C);
        L("[PLAYER_INIT] cdv=%p bsk=%p maxHp=%.1f hp=%.1f dead=%d life=%d", cdv, bsk, maxHp, origHp, (int)origDead, life0);

        // Test 2a: Heal from low HP
        *(float*)((char*)cdv + 0x58) = (maxHp > 25.f) ? (maxHp - 25.f) : 10.f;
        float lowHp = *(float*)((char*)cdv + 0x58);
        float healAmt = 99999.f; void* ha[1] = { &healAmt }; Il2CppObject* eh = nullptr;
        if (mHeal) g_api.runtime_invoke(mHeal, cdv, ha, &eh);
        float healedHp = *(float*)((char*)cdv + 0x58);
        L("[HEAL] %.1f -> %.1f (max=%.1f) exc=%p", lowHp, healedHp, maxHp, (void*)eh);

        // Test 2b: Revive from simulated IsDead=1 + Downed -> Up
        if (origDead == 0 && life0 == 0 && bsk && !IsBadReadPtr(bsk, 0x90) && mYnl && mSww) {
            // Simulate Downed state briefly via bsk.sww(1) + cdv.IsDead=1, then immediately revive with exact mod sequence
            *(float*)((char*)cdv + 0x58) = 0.f;
            *(unsigned char*)((char*)cdv + 0x5C) = 1;
            unsigned char downSt = 1; void* da[1] = { &downSt }; Il2CppObject* ed1 = nullptr;
            g_api.runtime_invoke(mSww, bsk, da, &ed1);
            int lifeDown = GetBool(mSvv);
            unsigned char deadDown = *(unsigned char*)((char*)cdv + 0x5C);

            // Execute mod MT_REVIVE sequence: cdv.ynl(2.5f) + bsk.sww(0)
            float grace = 2.5f; void* ga[1] = { &grace }; Il2CppObject* er1 = nullptr;
            g_api.runtime_invoke(mYnl, cdv, ga, &er1);
            unsigned char upSt = 0; void* ua[1] = { &upSt }; Il2CppObject* er2 = nullptr;
            g_api.runtime_invoke(mSww, bsk, ua, &er2);
            int lifeUp = GetBool(mSvv);
            unsigned char deadUp = *(unsigned char*)((char*)cdv + 0x5C);
            float hpUp = *(float*)((char*)cdv + 0x58);
            L("[REVIVE_DOWNED] down(life=%d,dead=%d,exc=%p) -> up(life=%d,dead=%d,hp=%.1f,exc=(%p,%p))",
              lifeDown, (int)deadDown, (void*)ed1, lifeUp, (int)deadUp, hpUp, (void*)er1, (void*)er2);
        } else {
            L("[REVIVE_SKIP_SIM] origDead=%d life0=%d bsk=%p", (int)origDead, life0, bsk);
        }
    } else {
        L("[PLAYER_INIT] cdv=null (not in match?) bsk=%p life=%d", bsk, life0);
    }

    if (g_slot && g_orig) *g_slot = g_orig;
    InterlockedExchange(&g_done, 2);
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("C:\\Users\\cxk\\Desktop\\mortuus\\out\\verify_revive_power_20261205.log", "w");
    L("=== verify_revive_power_20261205 ===");
    if (!Il2CppBind()) { L("Il2CppBind failed"); goto bye; }
    g_api.thread_attach(g_api.domain_get());

    cBnm = FC("", "bnm");
    cBbx = FC("", "bbx");
    cBsk = FC("", "bsk");
    cCdv = FC("", "cdv");
    if (cBnm) { mRaf = FM(cBnm, "raf", 0); mRaj = FM(cBnm, "raj", 0); mRag = FM(cBnm, "rag", 1); }
    if (cBbx) { mLqz = FM(cBbx, "lqz", 0); }
    if (cBsk) { fBuvr = FF(cBsk, "buvr"); mSvv = FM(cBsk, "svv", 0); mSww = FM(cBsk, "sww", 1); }
    if (cCdv) { fCbfj = FF(cCdv, "<cbfj>k__BackingField"); mYnl = FM(cCdv, "ynl", 1); mRev = FM(cCdv, "Revive", 0); mHeal = FM(cCdv, "Heal", 1); }
    L("[RESOLVE] bnm=%p(raf=%p,raj=%p,rag=%p) bbx=%p(lqz=%p) bsk=%p(buvr=%p,svv=%p,sww=%p) cdv=%p(cbfj=%p,ynl=%p,rev=%p,heal=%p)",
      (void*)cBnm, (void*)mRaf, (void*)mRaj, (void*)mRag,
      (void*)cBbx, (void*)mLqz,
      (void*)cBsk, (void*)fBuvr, (void*)mSvv, (void*)mSww,
      (void*)cCdv, (void*)fCbfj, (void*)mYnl, (void*)mRev, (void*)mHeal);

    {
        Il2CppClass* cInter = FC("Brutalist.Interaction", "Interactor");
        const MethodInfo* mUpd = cInter ? FM(cInter, "Update", 0) : nullptr;
        if (!mUpd) { L("Interactor.Update missing"); goto bye; }
        g_slot = (void**)mUpd;
        g_orig = *g_slot;
        DWORD oldp = 0;
        VirtualProtect(g_slot, sizeof(void*), PAGE_READWRITE, &oldp);
        *g_slot = (void*)&HookUpdate;
        for (int i = 0; i < 60 && g_done < 2; ++i) Sleep(50);
        if (g_done < 2) { *g_slot = g_orig; L("[TIMEOUT] hook did not fire (in main menu?)"); }
    }
bye:
    if (g_log) { fclose(g_log); g_log = nullptr; }
    Sleep(100);
    FreeLibraryAndExitThread(g_self, 0);
}

BOOL APIENTRY DllMain(HMODULE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
