// Card API reflection probe: print every method (with real param types) that takes a card (bmy)
// or lives on likely perk/ability classes, so we can find the "apply card properly" entry point.
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <string>
#include <vector>

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;
static void L(const char* fmt, ...) {
    if (!g_log) return;
    char b[1024]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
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
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(image_get_class_count); BIND(image_get_class);
    BIND(class_get_name); BIND(class_get_namespace); BIND(class_get_methods);
    BIND(method_get_name); BIND(method_get_param_count); BIND(method_get_param);
    BIND(type_get_name); BIND(class_from_name);
    return g_missing == 0;
}

static const char* TName(const Il2CppType* t) {
    if (!t) return "?";
    const char* n = g_api.type_get_name(t);
    return n ? n : "?";
}

static void DumpClassMethods(const char* ns, const char* name, const char* wantParam, int maxLines) {
    Il2CppClass* k = nullptr;
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n && !k; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(asms[i]);
        k = g_api.class_from_name(img, ns, name);
    }
    if (!k) { L("class %s.%s NOT FOUND", ns, name); return; }
    L("== %s.%s ==", ns, name);
    void* it = nullptr;
    int shown = 0;
    while (const MethodInfo* m = g_api.class_get_methods(k, &it)) {
        int pc = g_api.method_get_param_count(m);
        std::string sig;
        bool hit = (wantParam == nullptr);
        for (int p = 0; p < pc; ++p) {
            const char* tn = TName(g_api.method_get_param(m, p));
            if (wantParam && strstr(tn, wantParam)) hit = true;
            if (p) sig += ",";
            sig += tn;
        }
        if (!hit) continue;
        L("  %s(%s) rva=%s", g_api.method_get_name(m), sig.c_str(),
          (const char*)"?");
        if (++shown >= maxLines) break;
    }
    L("  -> shown %d", shown);
}

static DWORD WINAPI Worker(void*) {
    L("cardapi probe start");
    DumpClassMethods("", "bnb", "bmy", 40);
    DumpClassMethods("Brutalist.Dungeon", "DungeonRoguelike", "bmy", 20);
    DumpClassMethods("", "bmy", nullptr, 20);
    L("done");
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        char p[256];
        wsprintfA(p, "D:\\deepseek\\other\\mortuus_mod\\out\\cardapi_%p.log", (void*)h);
        g_log = fopen(p, "w");
        Il2CppBind();
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
