// ammo1.cpp - dump ProceduralGuns.ccb instances and find the live magazine/reserve ints
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <windows.h>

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
    BIND(array_length); BIND(object_get_class); BIND(class_get_name);
    BIND(class_get_fields); BIND(field_get_name); BIND(field_get_offset);
    BIND(class_instance_size); BIND(thread_attach); BIND(field_get_value);
    BIND(string_chars); BIND(class_get_parent);
    return true;
}

static Il2CppClass* FindCls(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** as = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(as[i]);
        Il2CppClass* c = g_api.class_from_name(img, ns, name);
        if (c) return c;
    }
    return nullptr;
}

// UnityEngine.Object.FindObjectsOfTypeAll(Type)
static Il2CppObject* FindAllOf(Il2CppClass* klass, int* countOut) {
    if (countOut) *countOut = 0;
    Il2CppClass* cObj = FindCls("UnityEngine", "Object");
    if (!cObj || !g_api.class_get_type || !g_api.type_get_object) return nullptr;
    g_api.runtime_class_init(klass);
    const Il2CppType* tp = g_api.class_get_type(klass);
    if (!tp) return nullptr;
    Il2CppObject* typeObj = g_api.type_get_object(tp);
    if (!typeObj) return nullptr;
    const MethodInfo* m = g_api.class_get_method_from_name(cObj, "FindObjectsOfTypeAll", 1);
    if (!m) return nullptr;
    void* a[1] = { typeObj };
    Il2CppObject* exc = nullptr;
    Il2CppObject* arr = g_api.runtime_invoke(m, nullptr, a, &exc);
    if (arr && countOut) *countOut = g_api.array_length(arr);
    return arr;
}

static DWORD WINAPI Worker(LPVOID) {
    Sleep(1000);
    g_api.thread_attach(g_api.domain_get());
    L("== ammo1 ==");
    Il2CppClass* c = FindCls("ProceduralGuns", "ccb");
    if (!c) c = FindCls("", "ccb");
    if (!c) { L("no ccb"); return 0; }
    L("ccb class=%p size=%d", (void*)c, g_api.class_instance_size(c));
    int n = 0;
    Il2CppObject* arr = FindAllOf(c, &n);
    L("FindAllOf(ccb) -> %p count=%d", (void*)arr, n);
    if (!arr || n <= 0) return 0;
    for (int i = 0; i < n && i < 4; ++i) {
        void* obj = nullptr; memcpy(&obj, (char*)arr + 0x20 + (size_t)i * 8, 8);
        if (!obj) continue;
        L("--- ccb[%d] %p", i, obj);
        const int ints[] = { 0x15C, 0x160, 0x1F0, 0x1F4, 0x1F8, 0x1FC, 0x200 };
        for (int k = 0; k < (int)(sizeof(ints) / sizeof(ints[0])); ++k) {
            int v = 0; memcpy(&v, (char*)obj + ints[k], 4);
            L("   +0x%03X int = %d", ints[k], v);
        }
        const int fl[] = { 0x80, 0x88, 0x8C, 0x98, 0xB4, 0x9C };
        for (int k = 0; k < (int)(sizeof(fl) / sizeof(fl[0])); ++k) {
            float f = 0.f; memcpy(&f, (char*)obj + fl[k], 4);
            L("   +0x%03X float = %.3f", fl[k], f);
        }
        unsigned char b = 0; memcpy(&b, (char*)obj + 0xB0, 1);
        L("   +0x0B0 infiniteMagazine = %d", (int)b);
    }
    L("done");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        char path[512];
        wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\ammo1_%p.log", (void*)h);
        g_log = fopen(path, "w");
        L("attached");
        if (!Il2CppBind()) { L("bind failed"); return TRUE; }
        L("bind ok");
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
