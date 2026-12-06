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
    ok &= BIND(image_get_name); ok &= BIND(image_get_class_count); ok &= BIND(image_get_class);
    ok &= BIND(class_from_name); ok &= BIND(class_get_parent); ok &= BIND(class_get_name);
    ok &= BIND(class_get_namespace); ok &= BIND(class_get_fields); ok &= BIND(class_get_methods);
    ok &= BIND(class_get_field_from_name); ok &= BIND(class_get_method_from_name);
    ok &= BIND(field_get_name); ok &= BIND(field_get_offset);
    ok &= BIND(method_get_name); ok &= BIND(method_get_param_count);
    ok &= BIND(field_static_get_value); ok &= BIND(object_get_class);
    ok &= BIND(runtime_invoke); ok &= BIND(thread_attach);
    ok &= BIND(array_length); ok &= BIND(string_chars); ok &= BIND(string_new);
    ok &= BIND(class_get_type); ok &= BIND(type_get_object);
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

static void DumpClassSummary(const char* tag, Il2CppClass* k) {
    if (!k) { L("[%s] NULL", tag); return; }
    L("[%s] %s.%s (parent=%s)", tag,
      g_api.class_get_namespace(k) ? g_api.class_get_namespace(k) : "",
      g_api.class_get_name(k) ? g_api.class_get_name(k) : "",
      g_api.class_get_parent(k) ? g_api.class_get_name(g_api.class_get_parent(k)) : "-");
    void* it = nullptr;
    while (FieldInfo* f = g_api.class_get_fields(k, &it)) {
        L("  F +0x%zx %s", g_api.field_get_offset(f), g_api.field_get_name(f));
    }
    it = nullptr; int mc = 0;
    while (const MethodInfo* m = g_api.class_get_methods(k, &it)) {
        const char* mn = g_api.method_get_name(m);
        if (mc < 60 && mn) L("  M %s(%u)", mn, g_api.method_get_param_count(m));
        mc++;
    }
}

static void** g_slot = nullptr;
static void* g_orig = nullptr;
static volatile LONG g_done = 0;

static void __cdecl HookUpdate(void* self, const MethodInfo* mi) {
    typedef void(__cdecl* fn_t)(void*, const MethodInfo*);
    if (g_orig) ((fn_t)g_orig)(self, mi);
    if (InterlockedCompareExchange(&g_done, 1, 0) != 0) return;

    // 1. Inspect live bz & ca (player speed + third person camera)
    Il2CppClass* cObj = FC("UnityEngine", "Object");
    const MethodInfo* mFind = cObj ? FM(cObj, "FindObjectsOfTypeAll", 1) : nullptr;
    Il2CppClass* cBz = FC("", "bz");
    Il2CppClass* cDw = FC("Brutalist.Dungeon", "DungeonWaves");
    Il2CppClass* cNp = FC("Brutalist.Net", "NetPlayer");
    Il2CppClass* cCam = FC("UnityEngine", "Camera");
    const MethodInfo* mFovGet = cCam ? FM(cCam, "get_fieldOfView", 0) : nullptr;

    if (mFind && cBz) {
        Il2CppObject* t = g_api.type_get_object(g_api.class_get_type(cBz));
        void* av[1] = { t }; Il2CppObject* e = nullptr;
        Il2CppObject* arr = g_api.runtime_invoke(mFind, nullptr, av, &e);
        if (!e && arr) {
            int n = (int)g_api.array_length(arr);
            L("[BZ] count=%d", n);
            for (int i = 0; i < n && i < 4; ++i) {
                void* bz = *(void**)((char*)arr + 0x20 + i * 8);
                if (!bz || IsBadReadPtr(bz, 0x100)) continue;
                void* ca = *(void**)((char*)bz + 0x28);
                void* meshRoot = *(void**)((char*)bz + 0x30);
                void* camFollow = *(void**)((char*)bz + 0x38);
                float maxMove = *(float*)((char*)bz + 0x40);
                float maxAir  = *(float*)((char*)bz + 0x50);
                float bcjy    = *(float*)((char*)bz + 0xE0);
                L("  bz[%d]=%p ca=%p mesh=%p follow=%p maxMove=%.2f maxAir=%.2f mul=%.3f", i, bz, ca, meshRoot, camFollow, maxMove, maxAir, bcjy);
                if (ca && !IsBadReadPtr(ca, 0xC0)) {
                    void* ucam = *(void**)((char*)ca + 0x20);
                    float defD = *(float*)((char*)ca + 0x34);
                    float minD = *(float*)((char*)ca + 0x38);
                    float maxD = *(float*)((char*)ca + 0x3C);
                    float tgtD = *(float*)((char*)ca + 0x9C);
                    float curD = *(float*)((char*)ca + 0xA4);
                    unsigned char allowTog = *(unsigned char*)((char*)ca + 0x78);
                    float fov = -1.f;
                    if (ucam && mFovGet) {
                        Il2CppObject* r = g_api.runtime_invoke(mFovGet, ucam, nullptr, &e);
                        if (!e && r) fov = *(float*)((char*)r + 0x10);
                    }
                    L("    ca: ucam=%p def=%.2f min=%.2f max=%.2f tgt=%.2f cur=%.2f allowTog=%u fov=%.1f",
                      ucam, defD, minD, maxD, tgtD, curD, allowTog, fov);
                }
            }
        }
    }

    // 2. Inspect DungeonWaves formulas (odk, odj, odt) for rounds 1, 5, 10, 15, 20, 26, 30
    if (cDw) {
        const MethodInfo* mOdk = FM(cDw, "odk", 1);
        const MethodInfo* mOdj = FM(cDw, "odj", 2);
        const MethodInfo* mOdt = FM(cDw, "odt", 1);
        void* dw = nullptr;
        if (mFind) {
            Il2CppObject* t = g_api.type_get_object(g_api.class_get_type(cDw));
            void* av[1] = { t }; Il2CppObject* e = nullptr;
            Il2CppObject* arr = g_api.runtime_invoke(mFind, nullptr, av, &e);
            if (!e && arr && g_api.array_length(arr) > 0) dw = *(void**)((char*)arr + 0x20);
        }
        int testRounds[7] = { 1, 5, 10, 15, 20, 26, 30 };
        for (int r : testRounds) {
            float hp = -1.f, rate = -1.f; int cnt = -1; Il2CppObject* e = nullptr;
            int rr = r, pl = 1;
            if (mOdk) { void* av[1] = { &rr }; Il2CppObject* res = g_api.runtime_invoke(mOdk, nullptr, av, &e); if (!e && res) hp = *(float*)((char*)res + 0x10); }
            if (mOdj) { void* av[2] = { &rr, &pl }; Il2CppObject* res = g_api.runtime_invoke(mOdj, nullptr, av, &e); if (!e && res) cnt = *(int*)((char*)res + 0x10); }
            if (mOdt && dw) { void* av[1] = { &rr }; Il2CppObject* res = g_api.runtime_invoke(mOdt, dw, av, &e); if (!e && res) rate = *(float*)((char*)res + 0x10); }
            L("[WAVE_FORMULA] R%2d -> hp=%.1f count(1p)=%d spawnInterval=%.3fs", r, hp, cnt, rate);
        }
        if (dw && !IsBadReadPtr(dw, 0x200)) {
            L("[DW] dw=%p curRound=%d bub=%p", dw, *(int*)((char*)dw + 0x178), *(void**)((char*)dw + 0x1E0));
        }
    }

    // 3. Inspect Steamworks.Data.Lobby & NetPlayer & cgr
    Il2CppClass* cLobby = FC("Steamworks.Data", "Lobby");
    Il2CppClass* cFriend = FC("Steamworks", "Friend");
    Il2CppClass* cCgr = cNp ? g_api.class_get_parent(cNp) : nullptr;
    DumpClassSummary("Lobby", cLobby);
    DumpClassSummary("Friend", cFriend);
    DumpClassSummary("cgr", cCgr);
    if (cCgr) {
        // Also check NetworkIdentity field class in cgr
        FieldInfo* fNi = FF(cCgr, "<netIdentity>k__BackingField");
        L("[cgr] fNi=%p", (void*)fNi);
    }
    if (cNp) {
        FieldInfo* fAll = FF(cNp, "All");
        FieldInfo* fLoc = FF(cNp, "<bmmy>k__BackingField");
        void *allLst = nullptr, *loc = nullptr;
        if (fAll) g_api.field_static_get_value(fAll, &allLst);
        if (fLoc) g_api.field_static_get_value(fLoc, &loc);
        int cnt = (allLst && !IsBadReadPtr(allLst, 0x20)) ? *(int*)((char*)allLst + 0x18) : -1;
        L("[NetPlayer] All=%p count=%d Local=%p", allLst, cnt, loc);
    }
    Il2CppClass* cBdn = FC("", "bdn");
    if (cBdn) {
        FieldInfo* fLob = FF(cBdn, "<bmxx>k__BackingField");
        L("[bdn] fLob=%p", (void*)fLob);
    }
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("C:\\Users\\cxk\\Desktop\\mortuus\\out\\audit_v35_20261205.log", "w");
    if (!Il2CppBind()) goto bye;
    g_api.thread_attach(g_api.domain_get());
    {
        Il2CppClass* cInt = FC("Brutalist.Interaction", "Interactor");
        const MethodInfo* mUpd = cInt ? FM(cInt, "Update", 0) : nullptr;
        if (!mUpd) { L("Interactor.Update missing"); goto bye; }
        g_slot = (void**)mUpd; g_orig = *g_slot;
        DWORD old = 0;
        VirtualProtect(g_slot, 8, PAGE_READWRITE, &old);
        *g_slot = (void*)&HookUpdate;
        VirtualProtect(g_slot, 8, old, &old);
        FlushInstructionCache(GetCurrentProcess(), g_slot, 8);
        for (int i = 0; i < 15 && !g_done; ++i) Sleep(50);

        VirtualProtect(g_slot, 8, PAGE_READWRITE, &old);
        *g_slot = g_orig;
        VirtualProtect(g_slot, 8, old, &old);
        FlushInstructionCache(GetCurrentProcess(), g_slot, 8);
        if (!g_done) {
            L("[INFO] Interactor.Update not ticking (in menu?); running direct metadata audit");
            HookUpdate(nullptr, nullptr);
        }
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
