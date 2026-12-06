// perktry.cpp - try bnb.crz("mags") as the real "give card by id" entry, and watch ccb multipliers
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
    BIND(array_length); BIND(thread_attach); BIND(field_static_get_value);
    BIND(class_get_field_from_name); BIND(object_get_class); BIND(class_get_name);
    BIND(method_get_param_count); BIND(method_get_param_name); BIND(type_get_name);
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

static void* FindAll1(Il2CppClass* klass) {
    Il2CppClass* cObj = FindCls("UnityEngine", "Object");
    if (!cObj) return nullptr;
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
    if (!arr) return nullptr;
    int len = g_api.array_length(arr);
    if (len <= 0) return nullptr;
    void* obj = nullptr; memcpy(&obj, (char*)arr + 0x20, 8);
    return obj;
}

static void DumpGun(const char* tag, void* w) {
    if (!w) { L("%s: no ccb", tag); return; }
    float fr = 0, magM = 0, resM = 0, dmg = 0, reload = 0;
    memcpy(&fr, (char*)w + 0x80, 4);
    memcpy(&magM, (char*)w + 0x88, 4);
    memcpy(&resM, (char*)w + 0x8C, 4);
    memcpy(&dmg, (char*)w + 0x68, 4);
    memcpy(&reload, (char*)w + 0x64, 4);
    int mag = 0, res = 0;
    memcpy(&mag, (char*)w + 0x15C, 4);
    memcpy(&res, (char*)w + 0x160, 4);
    L("%s: fireRate=%.3f magMul=%.3f resMul=%.3f dmgMul=%.3f reloadMul=%.3f mag=%d res=%d",
      tag, fr, magM, resM, dmg, reload, mag, res);
}

static DWORD WINAPI Worker(LPVOID) {
    Sleep(900);
    g_api.thread_attach(g_api.domain_get());
    L("== perktry ==");
    Il2CppClass* bnb = FindCls("", "bnb");
    Il2CppClass* ccb = FindCls("ProceduralGuns", "ccb");
    if (!ccb) ccb = FindCls("", "ccb");
    if (!bnb || !ccb) { L("missing class bnb=%p ccb=%p", (void*)bnb, (void*)ccb); return 0; }
    void* w = FindAll1(ccb);
    DumpGun("before", w);

    const MethodInfo* mcrz = g_api.class_get_method_from_name(bnb, "crz", 1);
    L("bnb.crz(1)=%p", (void*)mcrz);
    // create managed string via il2cpp_string_new
    typedef Il2CppString* (*NewStr)(const char*);
    NewStr newStr = (NewStr)GetProcAddress(GetModuleHandleW(L"GameAssembly.dll"), "il2cpp_string_new");
    L("string_new=%p", (void*)newStr);
    if (mcrz && newStr) {
        const char* ids[] = { "mags", "pockets" };
        for (int i = 0; i < 2; ++i) {
            Il2CppString* sid = newStr(ids[i]);
            void* a[1] = { sid };
            Il2CppObject* exc = nullptr;
            g_api.runtime_invoke(mcrz, nullptr, a, &exc);
            Sleep(500);
            L("crz('%s') exc=%p", ids[i], (void*)exc);
            DumpGun("after crz", w);
        }
    }
    L("done");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        char path[512];
        wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perktry_%p.log", (void*)h);
        g_log = fopen(path, "w");
        L("attached");
        if (!Il2CppBind()) { L("bind failed"); return TRUE; }
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
