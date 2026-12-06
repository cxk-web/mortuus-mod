#include "il2cpp_api.h"
#include <stdio.h>
#include <string.h>
#include <string>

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
    ok &= BIND(field_static_get_value); ok &= BIND(object_get_class);
    ok &= BIND(runtime_invoke); ok &= BIND(thread_attach);
    ok &= BIND(array_length); ok &= BIND(string_chars); ok &= BIND(string_new);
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
static std::string RdStr(void* s) {
    if (!s || IsBadReadPtr(s, 0x18)) return "";
    uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return "";
    std::string o;
    for (int i = 0; i < 120 && c[i]; ++i) o.push_back(c[i] < 128 ? (char)c[i] : '?');
    return o;
}

static void** g_slot = nullptr;
static void* g_orig = nullptr;
static volatile LONG g_done = 0;

static Il2CppClass *cXl = nullptr, *cZk = nullptr, *cYt = nullptr, *cMs = nullptr, *cCdv = nullptr, *cObj = nullptr;
static const MethodInfo *mJix = nullptr, *mJke = nullptr, *mEquip = nullptr, *mZkMount = nullptr, *mYtAll = nullptr, *mYtGet = nullptr, *mObjGetName = nullptr;
static FieldInfo *fZkMap = nullptr, *fMsGuns = nullptr, *fCbfj = nullptr;

static void __cdecl HookUpdate(void* self, const MethodInfo* mi) {
    typedef void(__cdecl* fn_t)(void*, const MethodInfo*);
    if (g_orig) ((fn_t)g_orig)(self, mi);
    if (InterlockedCompareExchange(&g_done, 1, 0) != 0) return;

    // 1. Auto-discovery & modded gun mount/equip test
    Il2CppObject* e = nullptr;
    void* fh = mJix ? (void*)g_api.runtime_invoke(mJix, nullptr, nullptr, &e) : nullptr;
    void* dictBllx = nullptr;
    const MethodInfo* mContainsKey = nullptr;
    if (fZkMap) g_api.field_static_get_value(fZkMap, &dictBllx);
    if (dictBllx) {
        Il2CppClass* dk = g_api.object_get_class((Il2CppObject*)dictBllx);
        mContainsKey = FM(dk, "ContainsKey", 1);
    }

    int vanillaCnt = 0, mountedModCnt = 0, ytCnt = 0, syncCnt = 0;
    int prevIdx = -1;
    std::string prevGunName;
    if (fh && !IsBadReadPtr(fh, 0x168)) {
        prevIdx = *(int*)((char*)fh + 0xB0);
        void* lst = *(void**)((char*)fh + 0x38);
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = *(void**)((char*)lst + 0x10);
            int sz = *(int*)((char*)lst + 0x18);
            for (int i = 0; i < sz && items; ++i) {
                void* xx = *(void**)((char*)items + 0x20 + i * 8);
                if (!xx || IsBadReadPtr(xx, 0x50)) continue;
                if (i == prevIdx) prevGunName = RdStr(*(void**)((char*)xx + 0x20));
                int isMod = 0;
                if (dictBllx && mContainsKey) {
                    void* av[1] = { xx }; Il2CppObject* e2 = nullptr;
                    Il2CppObject* r = g_api.runtime_invoke(mContainsKey, (Il2CppObject*)dictBllx, av, &e2);
                    if (!e2 && r) isMod = *(unsigned char*)((char*)r + 0x10);
                }
                if (isMod) mountedModCnt++; else vanillaCnt++;
            }
        }
    }

    void* firstCg = nullptr;
    std::string firstCgId, firstCgName;
    if (mYtAll) {
        e = nullptr;
        Il2CppObject* lst = g_api.runtime_invoke(mYtAll, nullptr, nullptr, &e);
        if (!e && lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = *(void**)((char*)lst + 0x10);
            int sz = *(int*)((char*)lst + 0x18);
            ytCnt = sz;
            if (sz > 0 && items) {
                firstCg = *(void**)((char*)items + 0x20);
                if (firstCg && !IsBadReadPtr(firstCg, 0x40)) {
                    firstCgId = RdStr(*(void**)((char*)firstCg + 0x18));
                    firstCgName = RdStr(*(void**)((char*)firstCg + 0x20));
                }
            }
        }
    }
    if (fMsGuns) {
        void* ms = nullptr; g_api.field_static_get_value(fMsGuns, &ms);
        if (ms && !IsBadReadPtr(ms, 0x20)) syncCnt = *(int*)((char*)ms + 0x18);
    }
    L("[DISCOVERY] fh=%p prevIdx=%d('%s') vanilla=%d mountedMod=%d ytAll=%d modSync=%d firstMod=('%s','%s')",
      fh, prevIdx, prevGunName.c_str(), vanillaCnt, mountedModCnt, ytCnt, syncCnt, firstCgId.c_str(), firstCgName.c_str());

    if (fh && firstCg && mZkMount && mJke) {
        void* w = *(void**)((char*)fh + 0x20);
        void* profBefore = (w && !IsBadReadPtr(w, 0x30)) ? *(void**)((char*)w + 0x20) : nullptr;
        int countBefore = *(int*)((char*)(*(void**)((char*)fh + 0x38)) + 0x18);
        unsigned char rep = 0;
        void* avMount[3] = { fh, firstCg, &rep };
        Il2CppObject* excMount = nullptr;
        Il2CppObject* xxObj = g_api.runtime_invoke(mZkMount, nullptr, avMount, &excMount);
        std::string xxName = (xxObj && !IsBadReadPtr(xxObj, 0x40)) ? RdStr(*(void**)((char*)xxObj + 0x20)) : "";
        std::string xxObjName;
        if (xxObj && mObjGetName) {
            Il2CppObject* eN = nullptr;
            Il2CppObject* rN = g_api.runtime_invoke(mObjGetName, xxObj, nullptr, &eN);
            if (!eN && rN) xxObjName = RdStr(rN);
        }
        int countAfter = *(int*)((char*)(*(void**)((char*)fh + 0x38)) + 0x18);
        int inBllx = 0;
        if (xxObj && dictBllx && mContainsKey) {
            void* av[1] = { xxObj }; Il2CppObject* e2 = nullptr;
            Il2CppObject* r = g_api.runtime_invoke(mContainsKey, (Il2CppObject*)dictBllx, av, &e2);
            if (!e2 && r) inBllx = *(unsigned char*)((char*)r + 0x10);
        }
        Il2CppObject* excEquip = nullptr;
        int equipRet = -1;
        std::string keyToUse = !xxObjName.empty() ? xxObjName : xxName;
        if (!excMount && !keyToUse.empty()) {
            Il2CppString* sn = g_api.string_new(keyToUse.c_str());
            unsigned char flg = 0;
            void* avEq[2] = { sn, &flg };
            Il2CppObject* rEq = g_api.runtime_invoke(mJke, (Il2CppObject*)fh, avEq, &excEquip);
            if (!excEquip && rEq) equipRet = *(unsigned char*)((char*)rEq + 0x10);
        }
        void* profAfter = (w && !IsBadReadPtr(w, 0x30)) ? *(void**)((char*)w + 0x20) : nullptr;
        int curIdxAfter = *(int*)((char*)fh + 0xB0);
        std::string curNameAfter;
        {
            void* lst = *(void**)((char*)fh + 0x38);
            void* items = *(void**)((char*)lst + 0x10);
            int sz = *(int*)((char*)lst + 0x18);
            if (curIdxAfter >= 0 && curIdxAfter < sz) {
                void* cx = *(void**)((char*)items + 0x20 + curIdxAfter * 8);
                if (cx && !IsBadReadPtr(cx, 0x40)) curNameAfter = RdStr(*(void**)((char*)cx + 0x20));
            }
        }
        L("[MOD_GUN_GIVE] mount xx=%p disp='%s' objName='%s' excMount=%p guns:%d->%d inBllx=%d | equip ret=%d excEquip=%p prof:%p->%p idx:%d->%d('%s')",
          (void*)xxObj, xxName.c_str(), xxObjName.c_str(), (void*)excMount, countBefore, countAfter, inBllx, equipRet, (void*)excEquip, profBefore, profAfter, prevIdx, curIdxAfter, curNameAfter.c_str());

        // Restore previous weapon so we don't disrupt the user's held gun
        if (prevIdx >= 0 && mEquip) {
            unsigned char flg = 0;
            void* avRest[2] = { &prevIdx, &flg };
            Il2CppObject* excRest = nullptr;
            g_api.runtime_invoke(mEquip, (Il2CppObject*)fh, avRest, &excRest);
            L("[MOD_GUN_RESTORE] prevIdx=%d excRest=%p curIdx=%d", prevIdx, (void*)excRest, *(int*)((char*)fh + 0xB0));
        }
    }

    // 2. Custom MaxHealth + God Mode coexistence test
    void* cdv = nullptr;
    if (fCbfj) g_api.field_static_get_value(fCbfj, &cdv);
    if (cdv && !IsBadReadPtr(cdv, 0x70)) {
        float origMax = *(float*)((char*)cdv + 0x20);
        float origHp  = *(float*)((char*)cdv + 0x58);
        unsigned char origInv = *(unsigned char*)((char*)cdv + 0x48);

        *(float*)((char*)cdv + 0x20) = 500.0f;
        *(float*)((char*)cdv + 0x58) = 500.0f;
        *(unsigned char*)((char*)cdv + 0x48) = 1;
        float setMax = *(float*)((char*)cdv + 0x20);
        float setHp  = *(float*)((char*)cdv + 0x58);
        unsigned char setInv = *(unsigned char*)((char*)cdv + 0x48);

        *(float*)((char*)cdv + 0x20) = origMax;
        *(float*)((char*)cdv + 0x58) = origHp;
        *(unsigned char*)((char*)cdv + 0x48) = origInv;
        float restMax = *(float*)((char*)cdv + 0x20);
        float restHp  = *(float*)((char*)cdv + 0x58);
        unsigned char restInv = *(unsigned char*)((char*)cdv + 0x48);
        L("[CUSTOM_MAXHP] orig=(max=%.1f,hp=%.1f,inv=%u) -> set=(max=%.1f,hp=%.1f,inv=%u) -> restored=(max=%.1f,hp=%.1f,inv=%u)",
          origMax, origHp, origInv, setMax, setHp, setInv, restMax, restHp, restInv);
    } else {
        L("[CUSTOM_MAXHP] cdv=%p unavailable", cdv);
    }
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("C:\\Users\\cxk\\Desktop\\mortuus\\out\\verify_v34_20261205.log", "w");
    if (!Il2CppBind()) goto bye;
    g_api.thread_attach(g_api.domain_get());
    {
        cXl = FC("", "xl"); cZk = FC("", "zk"); cYt = FC("", "yt");
        cMs = FC("Brutalist.Modding", "ModdedSync"); cCdv = FC("", "cdv");
        cObj = FC("UnityEngine", "Object");
        mObjGetName = cObj ? FM(cObj, "get_name", 0) : nullptr;
        mJix = cXl ? FM(cXl, "jix", 0) : nullptr;
        mJke = cXl ? FM(cXl, "jke", 2) : nullptr;
        mEquip = cXl ? FM(cXl, "Equip", 2) : nullptr;
        mZkMount = cZk ? FM(cZk, "kij", 3) : nullptr;
        mYtAll = cYt ? FM(cYt, "All", 0) : nullptr;
        mYtGet = cYt ? FM(cYt, "kdn", 1) : nullptr;
        fZkMap = cZk ? FF(cZk, "bllx") : nullptr;
        fMsGuns = cMs ? FF(cMs, "bfha") : nullptr;
        fCbfj = cCdv ? FF(cCdv, "<cbfj>k__BackingField") : nullptr;

        Il2CppClass* cInt = FC("Brutalist.Interaction", "Interactor");
        const MethodInfo* mUpd = cInt ? FM(cInt, "Update", 0) : nullptr;
        if (!mUpd) { L("Interactor.Update missing"); goto bye; }
        g_slot = (void**)mUpd;
        g_orig = *g_slot;
        DWORD old = 0;
        VirtualProtect(g_slot, 8, PAGE_READWRITE, &old);
        *g_slot = (void*)&HookUpdate;
        VirtualProtect(g_slot, 8, old, &old);
        FlushInstructionCache(GetCurrentProcess(), g_slot, 8);

        for (int i = 0; i < 60 && !g_done; ++i) Sleep(50);

        VirtualProtect(g_slot, 8, PAGE_READWRITE, &old);
        *g_slot = g_orig;
        VirtualProtect(g_slot, 8, old, &old);
        FlushInstructionCache(GetCurrentProcess(), g_slot, 8);
        Sleep(100);
    }
bye:
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
}

BOOL APIENTRY DllMain(HMODULE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
