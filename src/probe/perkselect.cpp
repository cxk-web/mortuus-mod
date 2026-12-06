// perkselect.cpp - test bnb.czq(bmy) as "apply card" and list bnb helpers
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <windows.h>

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;

static void L(const char* fmt, ...) {
    if (g_log) { va_list a; va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a); fputc('\n', g_log); fflush(g_log); }
}
template <typename T> static bool BindFn(T& fn, const char* name) {
    fn = (T)GetProcAddress(GetModuleHandleW(L"GameAssembly.dll"), name);
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("MISSING il2cpp_" #n); g_missing++; } } while (0)

Il2CppApi g_api{};
bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(class_from_name); BIND(class_get_method_from_name); BIND(runtime_invoke);
    BIND(field_static_get_value); BIND(field_get_value); BIND(class_get_fields);
    BIND(field_get_name); BIND(class_get_name); BIND(string_chars); BIND(object_get_class);
    BIND(array_length); BIND(class_get_parent); BIND(thread_attach); BIND(domain_get);
    BIND(string_length);
    return true;
}

static void* ReadListItems(void* list, size_t* count) {
    if (!list) { *count = 0; return nullptr; }
    void* items = *(void**)((char*)list + 0x10);
    int size = *(int*)((char*)list + 0x18);
    *count = (size_t)size;
    return items;
}

static const char* StrOf(void* s) {
    static char buf[128];
    if (!s) return "(null)";
    if (!g_api.string_chars) return "?";
    const uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return "?";
    int k = 0; for (; k < 120 && c[k]; ++k) buf[k] = (char)(c[k] < 128 ? c[k] : 63); buf[k] = 0;
    return buf;
}

static DWORD WINAPI Worker(LPVOID) {
    Sleep(1200);
    g_api.thread_attach(g_api.domain_get());
    L("== perkselect ==");
    Il2CppClass* bnb = nullptr;
    size_t n = 0;
    const Il2CppAssembly** as = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(as[i]);
        Il2CppClass* c = g_api.class_from_name(img, "", "bnb");
        if (c) { bnb = c; break; }
    }
    if (!bnb) { L("no bnb"); return 0; }
    FieldInfo* fbror = g_api.class_get_field_from_name(bnb, "bror");
    if (!fbror) { L("no bror"); return 0; }
    void* list = nullptr;
    g_api.field_static_get_value(fbror, &list);
    size_t cnt = 0;
    void* items = ReadListItems(list, &cnt);
    L("bror count=%zu items=%p", cnt, items);
    if (!items || cnt == 0) return 0;

    const MethodInfo* mczq = g_api.class_get_method_from_name(bnb, "czq", 1);
    const MethodInfo* mriw = g_api.class_get_method_from_name(bnb, "riw", 1);
    const MethodInfo* mriu = g_api.class_get_method_from_name(bnb, "riu", 0);
    L("methods czq=%p riw=%p riu=%p", (void*)mczq, (void*)mriw, (void*)mriu);

    for (int i = 0; i < 3 && i < (int)cnt; ++i) {
        void* card = ((void**)items)[i];
        Il2CppClass* cc = card ? g_api.object_get_class((Il2CppObject*)card) : nullptr;
        const char* cn = (cc && g_api.class_get_name) ? g_api.class_get_name(cc) : "?";
        const char* nm = card ? StrOf(*(void**)((char*)card + 0x10)) : "(null)";
        L("card[%d]=%p class=%s name=%s", i, card, cn, nm);
    }

    void* card0 = ((void**)items)[0];
    if (mczq && card0) {
        void* args[1] = { card0 };
        Il2CppObject* exc = nullptr;
        Il2CppObject* r = g_api.runtime_invoke(mczq, nullptr, args, &exc);
        L("czq(card0) -> %d exc=%p", r ? *(unsigned char*)((char*)r + 0x10) : -1, (void*)exc);
        Sleep(400);
    }
    if (mriw && card0) {
        void* args[1] = { card0 };
        Il2CppObject* exc = nullptr;
        g_api.runtime_invoke(mriw, nullptr, args, &exc);
        L("riw(card0) exc=%p", (void*)exc);
        Sleep(400);
    }
    if (mriu) {
        Il2CppObject* exc = nullptr;
        Il2CppObject* r = g_api.runtime_invoke(mriu, nullptr, nullptr, &exc);
        L("riu() -> %p exc=%p", (void*)r, (void*)exc);
    }
    L("done");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        char path[512];
        wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perksel_%p.log", (void*)h);
        g_log = fopen(path, "w");
        L("attached");
        if (!Il2CppBind()) { L("bind failed"); return TRUE; }
        L("bind ok");
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
