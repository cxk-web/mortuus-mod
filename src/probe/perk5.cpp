#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <windows.h>

Il2CppApi g_api{};

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;

static void L(const char* fmt, ...) {
    if (!g_log) return;
    va_list a; va_start(a, fmt);
    vfprintf(g_log, fmt, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
}

template <typename T> static bool BindFn(T& fn, const char* name) {
    fn = (T)GetProcAddress(GetModuleHandleA("GameAssembly.dll"), name);
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("MISSING il2cpp_" #n); g_missing++; } } while (0)

bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(class_from_name); BIND(class_get_method_from_name); BIND(class_get_methods);
    BIND(method_get_name); BIND(method_get_param_count); BIND(method_get_param);
    BIND(type_get_name); BIND(method_get_return_type); BIND(method_get_flags);
    BIND(thread_attach); BIND(class_get_name);
    return g_missing == 0;
}

static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** as = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; i++) {
        Il2CppClass* k = g_api.class_from_name(g_api.assembly_get_image(as[i]), ns, name);
        if (k) return k;
    }
    return nullptr;
}

static const char* TName(const Il2CppType* t) {
    if (!t) return "?";
    const char* n = g_api.type_get_name(t);
    return n ? n : "?";
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH];
    wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perk5_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!g_log) return 0;
    L("bind=%d missing=%d", Il2CppBind() ? 1 : 0, g_missing);
    g_api.thread_attach(g_api.domain_get());

    const char* classes[][2] = {
        { "Brutalist.Dungeon", "DungeonRoguelike" },
        { "", "bmy" },
        { "", "bnb" },
    };
    for (int ci = 0; ci < 3; ci++) {
        Il2CppClass* k = FindClass(classes[ci][0], classes[ci][1]);
        L("=== %s%s%s = %p", classes[ci][0], classes[ci][0][0] ? "." : "", classes[ci][1], (void*)k);
        if (!k) continue;
        void* iter = nullptr;
        const MethodInfo* m = nullptr;
        while ((m = g_api.class_get_methods(k, &iter)) != nullptr) {
            int pc = g_api.method_get_param_count(m);
            char buf[512];
            int off = sprintf(buf, "%s(", g_api.method_get_name(m));
            for (int i = 0; i < pc && off < 400; i++)
                off += sprintf(buf + off, "%s%s", i ? ", " : "", TName(g_api.method_get_param(m, i)));
            sprintf(buf + off, ") -> %s", TName(g_api.method_get_return_type(m)));
            L("  %s", buf);
        }
    }
    L("done");
    fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
