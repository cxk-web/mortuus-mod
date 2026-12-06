// Try every bnb static method that takes a card object, and watch ccb.reloadSpeedMultiplier / reserve.
// Logs flush before each call so a crash points at the culprit.
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <vector>

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;
static void L(const char* fmt, ...) {
    if (!g_log) return;
    char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, b);
    fflush(g_log);
}
template <typename T> static bool BindFn(T& fn, const char* name) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    fn = ga ? (T)GetProcAddress(ga, name) : nullptr;
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("MISSING il2cpp_" #n); g_missing++; } } while (0)

Il2CppApi g_api{};
bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image); BIND(class_from_name);
    BIND(class_get_field_from_name); BIND(field_static_get_value); BIND(class_get_method_from_name);
    BIND(class_get_methods); BIND(runtime_invoke); BIND(thread_attach); BIND(object_get_class);
    BIND(class_get_name); BIND(method_get_name); BIND(method_get_param_count); BIND(method_get_param);
    BIND(type_get_name);
    return g_missing == 0;
}

static Il2CppClass* Find(const char* ns, const char* nm) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(asms[i]);
        Il2CppClass* k = g_api.class_from_name(img, ns, nm);
        if (k) return k;
    }
    return nullptr;
}

static const char* PName(const Il2CppType* t) { const char* s = t ? g_api.type_get_name(t) : nullptr; return s ? s : "?"; }

// NOTE: never use class_get_type + type_get_object here -- that forces il2cpp_runtime_class_init
// and crashed the game (see scan7). Read the gun state through blq.All[0].+0x30 instead.
static void* FirstStaticListObj(const char* ns, const char* cls, const char* field) {
    Il2CppClass* k = Find(ns, cls);
    if (!k) return nullptr;
    FieldInfo* f = g_api.class_get_field_from_name(k, field);
    if (!f) return nullptr;
    void* lst = nullptr;
    g_api.field_static_get_value(f, &lst);
    if (!lst) return nullptr;
    void* items = nullptr; int size = 0;
    memcpy(&items, (char*)lst + 0x10, 8);
    memcpy(&size, (char*)lst + 0x18, 4);
    if (!items || size <= 0) return nullptr;
    void* o = nullptr;
    memcpy(&o, (char*)items + 0x20, 8);
    return o;
}

static void* CardById(Il2CppClass* pool, const char* want) {
    FieldInfo* f = g_api.class_get_field_from_name(pool, "bror");
    void* lst = nullptr; g_api.field_static_get_value(f, &lst);
    if (!lst) return nullptr;
    void* items = nullptr; int size = 0;
    memcpy(&items, (char*)lst + 0x10, 8);
    memcpy(&size, (char*)lst + 0x18, 4);
    for (int i = 0; i < size; ++i) {
        void* card = nullptr;
        memcpy(&card, (char*)items + 0x20 + (size_t)i * 8, 8);
        if (!card) continue;
        Il2CppString* idp = nullptr; memcpy(&idp, (char*)card + 0x10, 8);
        if (!idp) continue;
        const uint16_t* c = g_api.string_chars(idp);
        char buf[64] = {0};
        int k = 0; for (; k < 63 && c && c[k]; ++k) buf[k] = (char)c[k];
        if (!strcmp(buf, want)) return card;
    }
    return nullptr;
}

static void ReadGun(float* reload, float* dmg, int* reserve) {
    void* blq = FirstStaticListObj("", "blq", "All");
    if (!blq) blq = FirstStaticListObj("Assembly-CSharp", "blq", "All");
    if (!blq) return;
    void* w = nullptr; memcpy(&w, (char*)blq + 0x30, 8);
    if (!w) return;
    memcpy(reload, (char*)w + 0x64, 4);
    memcpy(dmg, (char*)w + 0x68, 4);
    memcpy(reserve, (char*)w + 0x160, 4);
}

static DWORD WINAPI Worker(void*) {
    Il2CppClass* pool = Find("", "bnb");
    if (!pool) { L("bnb not found"); FreeLibraryAndExitThread(g_self, 0); return 0; }
    void* mags = CardById(pool, "mags");
    void* pockets = CardById(pool, "pockets");
    L("cards mags=%p pockets=%p", mags, pockets);

    // collect candidates: static methods with exactly 1 param of type bmy
    std::vector<const MethodInfo*> cand;
    void* it = nullptr;
    while (const MethodInfo* m = g_api.class_get_methods(pool, &it)) {
        if (g_api.method_get_param_count(m) != 1) continue;
        const char* tn = PName(g_api.method_get_param(m, 0));
        if (strcmp(tn, "bmy") != 0) continue;
        cand.push_back(m);
    }
    L("candidates=%d", (int)cand.size());
    for (size_t i = 0; i < cand.size(); ++i) {
        const char* nm = g_api.method_get_name(cand[i]);
        float rl = 0, dmg = 0; int res = 0;
        ReadGun(&rl, &dmg, &res);
        L("[%d] calling %s(mags) before reload=%.3f res=%d", (int)i, nm, rl, res);
        void* argv[1]; argv[0] = mags;
        Il2CppObject* exc = nullptr;
        g_api.runtime_invoke(cand[i], nullptr, argv, &exc);
        Sleep(120);
        ReadGun(&rl, &dmg, &res);
        L("[%d] %s done exc=%p after reload=%.3f res=%d", (int)i, nm, (void*)exc, rl, res);
        if (pockets && res < 90) {
            L("[%d] calling %s(pockets)", (int)i, nm);
            argv[0] = pockets;
            exc = nullptr;
            g_api.runtime_invoke(cand[i], nullptr, argv, &exc);
            Sleep(120);
            ReadGun(&rl, &dmg, &res);
            L("[%d] after pockets res=%d", (int)i, res);
        }
        Sleep(200);
    }
    L("done");
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) {
        g_self = h; DisableThreadLibraryCalls(h);
        char p[256];
        wsprintfA(p, "D:\\deepseek\\other\\mortuus_mod\\out\\cardapply_%p.log", (void*)h);
        g_log = fopen(p, "w");
        Il2CppBind();
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
