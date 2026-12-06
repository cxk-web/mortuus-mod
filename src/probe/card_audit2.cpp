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
    ok &= BIND(array_length); ok &= BIND(string_chars); ok &= BIND(runtime_class_init);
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
static void RdStr(void* s, char* out, int cap) {
    out[0] = 0;
    if (!s || IsBadReadPtr(s, 0x18)) return;
    uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return;
    int k = 0; while (c[k] && k < cap - 1) { out[k] = (char)(c[k] < 128 ? c[k] : '?'); ++k; }
    out[k] = 0;
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("c:\\Users\\cxk\\Desktop\\mortuus\\out\\card_audit2.log", "w");
    if (!Il2CppBind()) { L("bind fail"); FreeLibraryAndExitThread(g_self, 1); return 1; }
    g_api.thread_attach(g_api.domain_get());

    // 1. btd Perk Machines
    if (Il2CppClass* cBtd = FC("", "btd")) {
        g_api.runtime_class_init(cBtd);
        const MethodInfo* mName = FM(cBtd, "tgl", 1);
        const MethodInfo* mCost = FM(cBtd, "Cost", 1);
        const MethodInfo* mHas  = FM(cBtd, "tgg", 1);
        L("=== btd perks (mName=%p mCost=%p mHas=%p) ===", mName, mCost, mHas);
        for (int i = 0; i < 16; ++i) {
            int idx = i; void* a[1] = { &idx };
            Il2CppObject* e = nullptr;
            Il2CppObject* rn = mName ? g_api.runtime_invoke(mName, nullptr, a, &e) : nullptr;
            char nm[96] = {}; RdStr(rn, nm, 96);
            int cost = -1, has = -1;
            if (mCost) { Il2CppObject* rc = g_api.runtime_invoke(mCost, nullptr, a, &e); if (rc) cost = *(int*)((char*)rc + 0x10); }
            if (mHas)  { Il2CppObject* rh = g_api.runtime_invoke(mHas, nullptr, a, &e);  if (rh) has = (int)*(unsigned char*)((char*)rh + 0x10); }
            if (nm[0] || cost > 0) L("  perk[%d] name='%s' cost=%d has=%d", i, nm, cost, has);
        }
    }

    // 2. xs.bkhd Optics
    if (Il2CppClass* cXs = FC("", "xs")) {
        g_api.runtime_class_init(cXs);
        FieldInfo* f = g_api.class_get_field_from_name(cXs, "bkhd");
        void* arr = nullptr; if (f) g_api.field_static_get_value(f, &arr);
        if (arr && !IsBadReadPtr(arr, 0x20)) {
            int len = (int)g_api.array_length((Il2CppObject*)arr);
            L("=== xs.bkhd optics count=%d ===", len);
            for (int i = 0; i < len; ++i) {
                void* o = *(void**)((char*)arr + 0x20 + i * 8);
                if (!o || IsBadReadPtr(o, 0x40)) continue;
                char s1[64], s2[64], s3[64];
                RdStr(*(void**)((char*)o + 0x10), s1, 64);
                RdStr(*(void**)((char*)o + 0x18), s2, 64);
                RdStr(*(void**)((char*)o + 0x20), s3, 64);
                L("  optic[%02d] id='%s' name='%s' desc='%s'", i, s1, s2, s3);
            }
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
