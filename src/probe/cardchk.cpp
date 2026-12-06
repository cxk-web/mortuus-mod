// Is bnb.czq(card) an "already owned" predicate? Compare a granted card (Double Jump) with a fresh one.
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
    BIND(runtime_invoke); BIND(thread_attach); BIND(string_chars); BIND(array_length);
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

static DWORD WINAPI Worker(void*) {
    Il2CppClass* pool = Find("", "bnb");
    if (!pool) { L("bnb not found"); FreeLibraryAndExitThread(g_self, 0); return 0; }
    FieldInfo* f = g_api.class_get_field_from_name(pool, "bror");
    void* lst = nullptr;
    g_api.field_static_get_value(f, &lst);
    if (!lst) { L("bror null"); FreeLibraryAndExitThread(g_self, 0); return 0; }
    void* items = nullptr; int size = 0;
    memcpy(&items, (char*)lst + 0x10, 8);
    memcpy(&size, (char*)lst + 0x18, 4);
    L("pool items=%p size=%d", items, size);
    const MethodInfo* czq = g_api.class_get_method_from_name(pool, "czq", 1);
    L("czq=%p", (void*)czq);
    if (!czq || !items) { FreeLibraryAndExitThread(g_self, 0); return 0; }
    for (int i = 0; i < size && i < 12; ++i) {
        void* card = nullptr;
        memcpy(&card, (char*)items + 0x20 + (size_t)i * 8, 8);
        if (!card) continue;
        void* idp = nullptr; memcpy(&idp, (char*)card + 0x10, 8);
        char idbuf[64] = {0};
        if (idp) { const uint16_t* c = g_api.string_chars((Il2CppString*)idp); if (c) { int k = 0; for (; k < 63 && c[k]; ++k) idbuf[k] = (char)c[k]; idbuf[k] = 0; } }
        void* argv[1]; argv[0] = card;
        Il2CppObject* exc = nullptr;
        Il2CppObject* r = g_api.runtime_invoke(czq, nullptr, argv, &exc);
        int val = -1;
        if (r) memcpy(&val, (char*)r + 0x10, 4);
        L("czq('%s') exc=%p -> %d", idbuf, (void*)exc, val);
    }
    L("done");
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) {
        g_self = h; DisableThreadLibraryCalls(h);
        char p[256];
        wsprintfA(p, "D:\\deepseek\\other\\mortuus_mod\\out\\cardchk_%p.log", (void*)h);
        g_log = fopen(p, "w");
        Il2CppBind();
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
