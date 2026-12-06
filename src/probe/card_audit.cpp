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
    ok &= BIND(image_get_name); ok &= BIND(class_from_name); ok &= BIND(class_get_parent);
    ok &= BIND(class_get_field_from_name); ok &= BIND(class_get_method_from_name);
    ok &= BIND(field_static_get_value); ok &= BIND(runtime_invoke); ok &= BIND(thread_attach);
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
    for (size_t i = 0; i < n; ++i) {
        if (Il2CppClass* k = g_api.class_from_name(g_api.assembly_get_image(a[i]), ns, nm)) return k;
    }
    return nullptr;
}
static const MethodInfo* FM(Il2CppClass* k, const char* nm, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, nm, argc)) return m;
    return nullptr;
}
static void RdStr(void* s, char* out, int cap) {
    out[0] = 0;
    if (!s || IsBadReadPtr(s, 0x18)) return;
    uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return;
    int k = 0; while (c[k] && k < cap - 1) { out[k] = (char)(c[k] < 128 ? c[k] : '?'); ++k; }
    out[k] = 0;
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("c:\\Users\\cxk\\Desktop\\mortuus\\out\\card_audit.log", "w");
    if (!Il2CppBind()) { L("bind fail"); FreeLibraryAndExitThread(g_self, 1); return 1; }
    g_api.thread_attach(g_api.domain_get());

    // 1. bve card pool & static state
    if (Il2CppClass* cBve = FC("", "bve")) {
        g_api.runtime_class_init(cBve);
        auto getSt = [&](const char* fn, void* dst) {
            FieldInfo* f = g_api.class_get_field_from_name(cBve, fn);
            if (f) g_api.field_static_get_value(f, dst);
            return f != nullptr;
        };
        int bxwa = -1; unsigned char bxwb = 0, bxwi = 0; float bxwh = 0;
        void *bxrr = nullptr, *bxrs = nullptr, *bxrt = nullptr, *bxru = nullptr, *bxwc = nullptr, *bxwe = nullptr, *bxwg = nullptr;
        getSt("bxrr", &bxrr); getSt("bxrs", &bxrs); getSt("bxrt", &bxrt); getSt("bxru", &bxru);
        getSt("bxwa", &bxwa); getSt("bxwb", &bxwb); getSt("bxwc", &bxwc); getSt("bxwe", &bxwe);
        getSt("bxwg", &bxwg); getSt("bxwh", &bxwh); getSt("bxwi", &bxwi);
        int ruSz = (bxru && !IsBadReadPtr(bxru, 0x20)) ? *(int*)((char*)bxru + 0x18) : -1;
        int rsCnt = (bxrs && !IsBadReadPtr(bxrs, 0x28)) ? *(int*)((char*)bxrs + 0x20) : -1;
        L("=== bve static: bxwa=%d bxwb=%d bxwi=%d bxwh=%.2f bxrs.cnt=%d bxru.sz=%d ===", bxwa, (int)bxwb, (int)bxwi, bxwh, rsCnt, ruSz);
        if (bxwc && !IsBadReadPtr(bxwc, 0x28)) {
            int len = (int)g_api.array_length((Il2CppObject*)bxwc);
            char buf[256] = {}; int p = 0;
            for (int i = 0; i < len && i < 16; ++i) p += snprintf(buf + p, sizeof(buf) - p, "%d ", (int)*((unsigned char*)bxwc + 0x20 + i));
            L("  bxwc[%d]: %s", len, buf);
        }
        if (bxwe && !IsBadReadPtr(bxwe, 0x28)) {
            int len = (int)g_api.array_length((Il2CppObject*)bxwe);
            char buf[256] = {}; int p = 0;
            for (int i = 0; i < len && i < 16; ++i) p += snprintf(buf + p, sizeof(buf) - p, "%d ", *(int*)((char*)bxwe + 0x20 + i * 4));
            L("  bxwe(Candy)[%d]: %s", len, buf);
        }
        if (bxwg && !IsBadReadPtr(bxwg, 0x28)) {
            int len = (int)g_api.array_length((Il2CppObject*)bxwg);
            char buf[256] = {}; int p = 0;
            for (int i = 0; i < len && i < 16; ++i) p += snprintf(buf + p, sizeof(buf) - p, "%d ", *(int*)((char*)bxwg + 0x20 + i * 4));
            L("  bxwg(Boost)[%d]: %s", len, buf);
        }
        if (bxru && !IsBadReadPtr(bxru, 0x20)) {
            void* items = *(void**)((char*)bxru + 0x10);
            int sz = *(int*)((char*)bxru + 0x18);
            L("  bxru owned order (%d):", sz);
            for (int i = 0; i < sz && i < 100; ++i) {
                char s[96]; RdStr(*(void**)((char*)items + 0x20 + i * 8), s, 96);
                L("    owned[%d] = '%s'", i, s);
            }
        }

        const MethodInfo* mStacks = FM(cBve, "Stacks", 1);
        const MethodInfo* mUum = FM(cBve, "uum", 1);
        const MethodInfo* mUul = FM(cBve, "uul", 1);
        const MethodInfo* mUuw = FM(cBve, "uuw", 0);
        if (mUuw) {
            Il2CppObject* exc = nullptr;
            Il2CppObject* r = g_api.runtime_invoke(mUuw, nullptr, nullptr, &exc);
            int v = r ? *(int*)((char*)r + 0x10) : -1;
            L("  bve.uuw() = %d (exc=%p)", v, (void*)exc);
        }
        if (bxrr && !IsBadReadPtr(bxrr, 0x20)) {
            void* items = *(void**)((char*)bxrr + 0x10);
            int sz = *(int*)((char*)bxrr + 0x18);
            L("=== bve.bxrr count=%d ===", sz);
            for (int i = 0; i < sz; ++i) {
                void* card = *(void**)((char*)items + 0x20 + i * 8);
                if (!card || IsBadReadPtr(card, 0x50)) continue;
                char id[64], title[64], desc[128], pre[64], optic[64];
                RdStr(*(void**)((char*)card + 0x10), id, 64);
                RdStr(*(void**)((char*)card + 0x18), title, 64);
                RdStr(*(void**)((char*)card + 0x20), desc, 128);
                RdStr(*(void**)((char*)card + 0x38), pre, 64);
                RdStr(*(void**)((char*)card + 0x48), optic, 64);
                int rar = *(int*)((char*)card + 0x28);
                int maxS = *(int*)((char*)card + 0x2C);
                int b30 = (int)*(unsigned char*)((char*)card + 0x30);
                int elem = (int)*(unsigned char*)((char*)card + 0x40);
                int minR = *(int*)((char*)card + 0x44);
                int stacks = -1, canTake = -1, isInf = -1;
                if (mStacks) {
                    void* a[1] = { *(void**)((char*)card + 0x10) };
                    Il2CppObject* e = nullptr;
                    Il2CppObject* r = g_api.runtime_invoke(mStacks, nullptr, a, &e);
                    if (r) stacks = *(int*)((char*)r + 0x10);
                }
                if (mUum) {
                    void* a[1] = { card };
                    Il2CppObject* e = nullptr;
                    Il2CppObject* r = g_api.runtime_invoke(mUum, nullptr, a, &e);
                    if (r) canTake = (int)*(unsigned char*)((char*)r + 0x10);
                }
                if (mUul) {
                    void* a[1] = { card };
                    Il2CppObject* e = nullptr;
                    Il2CppObject* r = g_api.runtime_invoke(mUul, nullptr, a, &e);
                    if (r) isInf = (int)*(unsigned char*)((char*)r + 0x10);
                }
                L("[%02d] id='%s' title='%s' rar=%d maxS=%d b30=%d pre='%s' elem=%d minR=%d opt='%s' stacks=%d uum=%d uul=%d | desc='%s'",
                  i, id, title, rar, maxS, b30, pre, elem, minR, optic, stacks, canTake, isInf, desc);
            }
        }
    }

    // 2. brz.buqe (weapon upgrades)
    if (Il2CppClass* cBrz = FC("", "brz")) {
        g_api.runtime_class_init(cBrz);
        FieldInfo* f = g_api.class_get_field_from_name(cBrz, "buqe");
        void* arr = nullptr; if (f) g_api.field_static_get_value(f, &arr);
        if (arr && !IsBadReadPtr(arr, 0x20)) {
            int len = (int)g_api.array_length((Il2CppObject*)arr);
            L("=== brz.buqe (weapon upgrades) count=%d ===", len);
            for (int i = 0; i < len; ++i) {
                void* u = *(void**)((char*)arr + 0x20 + i * 8);
                if (!u || IsBadReadPtr(u, 0x30)) continue;
                char s1[64], s2[64], s3[128], s4[64];
                RdStr(*(void**)((char*)u + 0x10), s1, 64);
                RdStr(*(void**)((char*)u + 0x18), s2, 64);
                RdStr(*(void**)((char*)u + 0x20), s3, 128);
                RdStr(*(void**)((char*)u + 0x28), s4, 64);
                L("  wpnUpg[%d] id='%s' name='%s' desc='%s' s4='%s'", i, s1, s2, s3, s4);
            }
        }
    }

    // 3. bsd.busm (melee upgrades)
    if (Il2CppClass* cBsd = FC("", "bsd")) {
        g_api.runtime_class_init(cBsd);
        FieldInfo* f = g_api.class_get_field_from_name(cBsd, "busm");
        void* arr = nullptr; if (f) g_api.field_static_get_value(f, &arr);
        if (arr && !IsBadReadPtr(arr, 0x20)) {
            int len = (int)g_api.array_length((Il2CppObject*)arr);
            L("=== bsd.busm (melee upgrades) count=%d ===", len);
            for (int i = 0; i < len; ++i) {
                void* u = *(void**)((char*)arr + 0x20 + i * 8);
                if (!u || IsBadReadPtr(u, 0x30)) continue;
                char s1[64], s2[64], s3[128], s4[64];
                RdStr(*(void**)((char*)u + 0x10), s1, 64);
                RdStr(*(void**)((char*)u + 0x18), s2, 64);
                RdStr(*(void**)((char*)u + 0x20), s3, 128);
                RdStr(*(void**)((char*)u + 0x28), s4, 64);
                L("  meleeUpg[%d] id='%s' name='%s' desc='%s' s4='%s'", i, s1, s2, s3, s4);
            }
        }
    }

    // 4. CustomPerk (hx.bfgs)
    if (Il2CppClass* cHx = FC("", "hx")) {
        g_api.runtime_class_init(cHx);
        FieldInfo* f = g_api.class_get_field_from_name(cHx, "bfgs");
        void* lst = nullptr; if (f) g_api.field_static_get_value(f, &lst);
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            int sz = *(int*)((char*)lst + 0x18);
            L("=== hx.bfgs (CustomPerk) count=%d ===", sz);
        }
    }

    if (g_log) fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE m, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(m); g_self = m; HANDLE h = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); if (h) CloseHandle(h); }
    return TRUE;
}
