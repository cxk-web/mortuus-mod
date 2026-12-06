// zstats.cpp - verify bvz+0x20 really is the EnemyStats instance and what MoveSpeed reads
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <windows.h>
#include <vector>

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static void L(const char* fmt, ...) {
    if (!g_log) return;
    va_list a; va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a); fputc('\n', g_log); fflush(g_log);
}
template <typename T> static bool BindFn(T& fn, const char* name) {
    fn = (T)GetProcAddress(GetModuleHandleW(L"GameAssembly.dll"), name);
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) L("MISSING il2cpp_" #n); } while (0)

Il2CppApi g_api{};
bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(class_from_name); BIND(class_get_method_from_name); BIND(runtime_invoke);
    BIND(class_get_type); BIND(type_get_object); BIND(runtime_class_init);
    BIND(array_length); BIND(thread_attach); BIND(object_get_class); BIND(class_get_name);
    return true;
}

static Il2CppClass* FindCls(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** as = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(as[i]), ns, name);
        if (c) return c;
    }
    return nullptr;
}

static std::vector<void*> FindAll(Il2CppClass* klass) {
    std::vector<void*> out;
    Il2CppClass* cObj = FindCls("UnityEngine", "Object");
    if (!cObj || !klass) return out;
    g_api.runtime_class_init(klass);
    const Il2CppType* tp = g_api.class_get_type(klass);
    if (!tp) return out;
    Il2CppObject* typeObj = g_api.type_get_object(tp);
    if (!typeObj) return out;
    const MethodInfo* m = g_api.class_get_method_from_name(cObj, "FindObjectsOfTypeAll", 1);
    if (!m) return out;
    void* a[1] = { typeObj };
    Il2CppObject* exc = nullptr;
    Il2CppObject* arr = g_api.runtime_invoke(m, nullptr, a, &exc);
    if (!arr) return out;
    int len = g_api.array_length(arr);
    for (int i = 0; i < len; ++i) {
        void* o = nullptr;
        memcpy(&o, (char*)arr + 0x20 + 8 * i, 8);
        if (o) out.push_back(o);
    }
    return out;
}

static const char* ClsName(void* obj) {
    if (!obj) return "null";
    Il2CppClass* k = g_api.object_get_class((Il2CppObject*)obj);
    if (!k) return "?";
    const char* n = g_api.class_get_name(k);
    return n ? n : "?";
}

static DWORD WINAPI Worker(LPVOID) {
    Sleep(800);
    g_api.thread_attach(g_api.domain_get());
    L("== zstats ==");
    Il2CppClass* bvz = FindCls("", "bvz");
    L("class bvz=%p", (void*)bvz);
    auto zs = FindAll(bvz);
    L("zombies=%zu", zs.size());
    for (size_t i = 0; i < zs.size() && i < 8; ++i) {
        void* z = zs[i];
        void* st = nullptr; memcpy(&st, (char*)z + 0x20, 8);
        float ms = 0; if (st) memcpy(&ms, (char*)st + 0x3C, 4);
        float hp = 0; memcpy(&hp, (char*)z + 0x78, 4);
        L("[%zu] z=%p cls=%s stats=%p statsCls=%s moveSpeed=%.3f hp=%.1f",
          i, z, ClsName(z), st, ClsName(st), ms, hp);
    }
    L("done");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        char path[512];
        wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\zstats_%p.log", (void*)h);
        g_log = fopen(path, "w");
        L("attached");
        if (!Il2CppBind()) { L("bind failed"); return TRUE; }
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
