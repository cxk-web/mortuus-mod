// perktry2.cpp - prove bnb.crz(id) actually records ownership: watch bnb owns-dictionary size + czq(card)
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
    BIND(field_static_get_value); BIND(class_get_field_from_name); BIND(thread_attach);
    BIND(array_length); BIND(class_instance_size);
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

static int DictCount(void* dict) {
    if (!dict) return -1;
    int c = -1;
    memcpy(&c, (char*)dict + 0x20, 4);
    return c;
}

static DWORD WINAPI Worker(LPVOID) {
    Sleep(800);
    g_api.thread_attach(g_api.domain_get());
    L("== perktry2 ==");
    Il2CppClass* bnb = FindCls("", "bnb");
    if (!bnb) { L("no bnb"); return 0; }

    // owned cards dictionary
    FieldInfo* fOwn = g_api.class_get_field_from_name(bnb, "bros");
    void* own = nullptr;
    if (fOwn) g_api.field_static_get_value(fOwn, &own);
    L("bros field=%p value=%p count=%d", (void*)fOwn, own, DictCount(own));

    const MethodInfo* mcrz = g_api.class_get_method_from_name(bnb, "crz", 1);
    typedef Il2CppString* (*NewStr)(const char*);
    NewStr newStr = (NewStr)GetProcAddress(GetModuleHandleW(L"GameAssembly.dll"), "il2cpp_string_new");
    if (!mcrz || !newStr) { L("crz=%p string_new=%p", (void*)mcrz, (void*)newStr); return 0; }

    const char* ids[] = { "iron", "hollow", "mags" };
    for (int i = 0; i < 3; ++i) {
        Il2CppString* sid = newStr(ids[i]);
        void* a[1] = { sid };
        Il2CppObject* exc = nullptr;
        g_api.runtime_invoke(mcrz, nullptr, a, &exc);
        Sleep(300);
        void* own2 = nullptr;
        if (fOwn) g_api.field_static_get_value(fOwn, &own2);
        L("after crz('%s'): exc=%p own=%p count=%d", ids[i], (void*)exc, own2, DictCount(own2));
    }
    L("done");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        char path[512];
        wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perktry2_%p.log", (void*)h);
        g_log = fopen(path, "w");
        L("attached");
        if (!Il2CppBind()) { L("bind failed"); return TRUE; }
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
