#include "il2cpp_api.h"
#include <stdio.h>
#include <string.h>
#include <vector>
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
    ok &= BIND(image_get_name); ok &= BIND(class_from_name); ok &= BIND(class_get_parent);
    ok &= BIND(class_get_field_from_name); ok &= BIND(class_get_method_from_name);
    ok &= BIND(field_static_get_value); ok &= BIND(field_static_set_value);
    ok &= BIND(runtime_invoke); ok &= BIND(thread_attach);
    ok &= BIND(array_length); ok &= BIND(string_chars); ok &= BIND(string_new);
    ok &= BIND(runtime_class_init);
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
static std::string RdStr(void* s) {
    if (!s || IsBadReadPtr(s, 0x18)) return "";
    uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return "";
    std::string out;
    for (int k = 0; k < 120 && c[k]; ++k) out.push_back(c[k] < 128 ? (char)c[k] : '?');
    return out;
}

static Il2CppClass *cBve = nullptr, *cRogue = nullptr, *cCdv = nullptr, *cXl = nullptr;
static const MethodInfo *mGive = nullptr, *mFind = nullptr, *mStacks = nullptr, *mTotal = nullptr, *mUnlockElem = nullptr, *mReset = nullptr, *mUpi = nullptr;
static void** g_slot = nullptr;
static void* g_orig = nullptr;
static volatile LONG g_done = 0;
static int g_step = 0;
static std::vector<std::string> g_ids;

static int GetStacks(const std::string& id) {
    Il2CppString* s = g_api.string_new(id.c_str());
    void* a[1] = { s }; Il2CppObject* e = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(mStacks, nullptr, a, &e);
    return (!e && r) ? *(int*)((char*)r + 0x10) : -1;
}
static int GetTotal() {
    Il2CppObject* e = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(mTotal, nullptr, nullptr, &e);
    return (!e && r) ? *(int*)((char*)r + 0x10) : -1;
}
static int GetOwnedUnique() {
    FieldInfo* f = g_api.class_get_field_from_name(cBve, "bxru");
    void* ru = nullptr; if (f) g_api.field_static_get_value(f, &ru);
    return (ru && !IsBadReadPtr(ru, 0x20)) ? *(int*)((char*)ru + 0x18) : -1;
}
static float GetPlayerMaxHp() {
    FieldInfo* f = cCdv ? g_api.class_get_field_from_name(cCdv, "<cbfj>k__BackingField") : nullptr;
    void* p = nullptr; if (f) g_api.field_static_get_value(f, &p);
    return (p && !IsBadReadPtr(p, 0x60)) ? *(float*)((char*)p + 0x20) : -1.f;
}
static float GetGunReload() {
    FieldInfo* f = cXl ? g_api.class_get_field_from_name(cXl, "<bjxs>k__BackingField") : nullptr;
    void* xl = nullptr; if (f) g_api.field_static_get_value(f, &xl);
    void* w = (xl && !IsBadReadPtr(xl, 0x40)) ? *(void**)((char*)xl + 0x20) : nullptr;
    return (w && !IsBadReadPtr(w, 0x180)) ? *(float*)((char*)w + 0x64) : -1.f;
}

static bool GrantOneMT(const std::string& id) {
    Il2CppString* sid = g_api.string_new(id.c_str());
    void* fa[1] = { sid }; Il2CppObject* e = nullptr;
    void* card = g_api.runtime_invoke(mFind, nullptr, fa, &e);
    if (e || !card || IsBadReadPtr(card, 0x50)) return false;
    int maxS = *(int*)((char*)card + 0x2C);
    int curS = GetStacks(id);
    if (maxS > 0 && curS >= maxS) return false;
    std::string pre = RdStr(*(void**)((char*)card + 0x38));
    if (!pre.empty() && GetStacks(pre) <= 0) {
        GrantOneMT(pre);
    }
    unsigned char bxwb = 0;
    FieldInfo* fb = g_api.class_get_field_from_name(cBve, "bxwb");
    if (fb) g_api.field_static_set_value(fb, &bxwb);
    unsigned char elem = *(unsigned char*)((char*)card + 0x40);
    if (elem != 0 && mUnlockElem) {
        void* ea[1] = { &elem }; Il2CppObject* ee = nullptr;
        g_api.runtime_invoke(mUnlockElem, nullptr, ea, &ee);
    }
    e = nullptr;
    g_api.runtime_invoke(mGive, nullptr, fa, &e);
    return e == nullptr && GetStacks(id) == curS + 1;
}

static void HookRogueUpdate(void* self, const MethodInfo* m) {
    if (!g_done) {
        if (g_step == 0) {
            L("[INIT] bxru=%d uuw=%d maxHp=%.1f gunReload=%.3f", GetOwnedUnique(), GetTotal(), GetPlayerMaxHp(), GetGunReload());
            // Collect all cards in bve.bxrr
            FieldInfo* f = g_api.class_get_field_from_name(cBve, "bxrr");
            void* lst = nullptr; if (f) g_api.field_static_get_value(f, &lst);
            if (lst && !IsBadReadPtr(lst, 0x20)) {
                void* items = *(void**)((char*)lst + 0x10);
                int sz = *(int*)((char*)lst + 0x18);
                for (int i = 0; i < sz; ++i) {
                    void* c = *(void**)((char*)items + 0x20 + i * 8);
                    if (c && !IsBadReadPtr(c, 0x50)) g_ids.push_back(RdStr(*(void**)((char*)c + 0x10)));
                }
            }
            L("[POOL] bve.bxrr dynamic count=%d", (int)g_ids.size());
        } else if (g_step == 1) {
            bool ok = GrantOneMT("mags");
            L("[TEST 1: mags] ok=%d stacks=%d reload=%.3f bxru=%d uuw=%d", ok?1:0, GetStacks("mags"), GetGunReload(), GetOwnedUnique(), GetTotal());
        } else if (g_step == 2) {
            bool ok = GrantOneMT("iron");
            L("[TEST 2: iron] ok=%d stacks=%d maxHp=%.1f bxru=%d uuw=%d", ok?1:0, GetStacks("iron"), GetPlayerMaxHp(), GetOwnedUnique(), GetTotal());
        } else if (g_step == 3) {
            bool ok = GrantOneMT("slidespeed"); // requires slide -> auto-prereq!
            L("[TEST 3: auto-prereq slidespeed] ok=%d slide=%d slidespeed=%d bxru=%d uuw=%d", ok?1:0, GetStacks("slide"), GetStacks("slidespeed"), GetOwnedUnique(), GetTotal());
        } else if (g_step == 4) {
            bool ok = GrantOneMT("conductor"); // element 1 Lightning
            FieldInfo* fc = g_api.class_get_field_from_name(cBve, "bxwc");
            void* arr = nullptr; if (fc) g_api.field_static_get_value(fc, &arr);
            int e1 = (arr && !IsBadReadPtr(arr, 0x28)) ? (int)*((unsigned char*)arr + 0x21) : -1;
            L("[TEST 4: element conductor] ok=%d stacks=%d bxwc[1]=%d bxru=%d uuw=%d", ok?1:0, GetStacks("conductor"), e1, GetOwnedUnique(), GetTotal());
        } else if (g_step >= 5 && g_step < 5 + (int)g_ids.size()) {
            const std::string& id = g_ids[g_step - 5];
            if (GetStacks(id) == 0) GrantOneMT(id);
        } else if (g_step == 5 + (int)g_ids.size()) {
            FieldInfo* fc = g_api.class_get_field_from_name(cBve, "bxwc");
            void* arr = nullptr; if (fc) g_api.field_static_get_value(fc, &arr);
            int e1=-1,e2=-1,e3=-1,e4=-1,e5=-1;
            if (arr && !IsBadReadPtr(arr, 0x28)) {
                e1=*((unsigned char*)arr+0x21); e2=*((unsigned char*)arr+0x22); e3=*((unsigned char*)arr+0x23);
                e4=*((unsigned char*)arr+0x24); e5=*((unsigned char*)arr+0x25);
            }
            L("[TEST 5: ALL %d CARDS] bxru=%d uuw=%d maxHp=%.1f reload=%.3f elems=(%d,%d,%d,%d,%d)",
              (int)g_ids.size(), GetOwnedUnique(), GetTotal(), GetPlayerMaxHp(), GetGunReload(), e1, e2, e3, e4, e5);
        } else if (g_step == 6 + (int)g_ids.size()) {
            bool dupBlocked = !GrantOneMT("doublejump");
            bool stackOk = GrantOneMT("mags");
            L("[TEST 6: cap & stack] doublejump_dup_blocked=%d(stacks=%d) mags_stack2=%d(stacks=%d reload=%.3f uuw=%d)",
              dupBlocked?1:0, GetStacks("doublejump"), stackOk?1:0, GetStacks("mags"), GetGunReload(), GetTotal());
        } else if (g_step == 7 + (int)g_ids.size()) {
            // Cleanly reset back to 0 cards so user's game session stays untouched!
            Il2CppObject* e = nullptr;
            if (mReset) g_api.runtime_invoke(mReset, nullptr, nullptr, &e);
            if (mUpi && self) g_api.runtime_invoke(mUpi, self, nullptr, &e);
            L("[CLEANUP] reset complete bxru=%d uuw=%d maxHp=%.1f reload=%.3f", GetOwnedUnique(), GetTotal(), GetPlayerMaxHp(), GetGunReload());
            InterlockedExchange(&g_done, 1);
        }
        ++g_step;
    }
    if (g_orig) ((void(*)(void*, const MethodInfo*))g_orig)(self, m);
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("c:\\Users\\cxk\\Desktop\\mortuus\\out\\verify_cards_20261205.log", "w");
    if (!Il2CppBind()) { L("bind fail"); FreeLibraryAndExitThread(g_self, 1); return 1; }
    g_api.thread_attach(g_api.domain_get());

    cBve = FC("", "bve");
    cRogue = FC("Brutalist.Dungeon", "DungeonRoguelike");
    cCdv = FC("", "cdv");
    cXl = FC("", "xl");
    if (cBve) {
        g_api.runtime_class_init(cBve);
        mGive = FM(cBve, "uuv", 1);
        mFind = FM(cBve, "ush", 1);
        mStacks = FM(cBve, "Stacks", 1);
        mTotal = FM(cBve, "uuw", 0);
        mUnlockElem = FM(cBve, "uuo", 1);
        mReset = FM(cBve, "uvg", 0);
    }
    const MethodInfo* mUpd = cRogue ? FM(cRogue, "Update", 0) : nullptr;
    mUpi = cRogue ? FM(cRogue, "upi", 0) : nullptr;
    if (!mUpd || !mGive || !mFind || !mStacks) {
        L("missing methods upd=%p give=%p find=%p stacks=%p", mUpd, mGive, mFind, mStacks);
        if (g_log) fclose(g_log);
        FreeLibraryAndExitThread(g_self, 1);
        return 1;
    }

    g_slot = (void**)mUpd;
    g_orig = *g_slot;
    DWORD old = 0;
    VirtualProtect(g_slot, 8, PAGE_READWRITE, &old);
    *g_slot = (void*)&HookRogueUpdate;
    VirtualProtect(g_slot, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), g_slot, 8);

    DWORD t0 = GetTickCount();
    while (!g_done && GetTickCount() - t0 < 6000) Sleep(50);

    VirtualProtect(g_slot, 8, PAGE_READWRITE, &old);
    *g_slot = g_orig;
    VirtualProtect(g_slot, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), g_slot, 8);
    Sleep(100);
    L("[DONE] done=%ld steps=%d", g_done, g_step);
    if (g_log) fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE m, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(m); g_self = m; HANDLE h = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); if (h) CloseHandle(h); }
    return TRUE;
}
