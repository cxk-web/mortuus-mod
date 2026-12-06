// perkdump.cpp - dump every card in bnb.bror: id, description, and the int/enum fields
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
    BIND(class_from_name); BIND(class_get_field_from_name); BIND(field_static_get_value);
    BIND(string_chars); BIND(thread_attach);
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

static void CopyStr(void* str, char* out, int cap) {
    out[0] = 0;
    if (!str) return;
    uint16_t* c = g_api.string_chars((Il2CppString*)str);
    if (!c) return;
    int k = 0;
    while (c[k] && k < cap - 1) { out[k] = (char)(c[k] < 128 ? c[k] : '?'); ++k; }
    out[k] = 0;
}

static DWORD WINAPI Worker(LPVOID) {
    Sleep(900);
    g_api.thread_attach(g_api.domain_get());
    L("== perkdump ==");
    Il2CppClass* bnb = FindCls("", "bnb");
    if (!bnb) { L("no bnb"); return 0; }
    FieldInfo* fbror = g_api.class_get_field_from_name(bnb, "bror");
    if (!fbror) { L("no bror"); return 0; }
    void* list = nullptr; g_api.field_static_get_value(fbror, &list);
    if (!list) { L("no list"); return 0; }
    void* items = nullptr; memcpy(&items, (char*)list + 0x10, 8);
    int size = 0; memcpy(&size, (char*)list + 0x18, 4);
    L("cards=%d", size);
    for (int i = 0; i < size; ++i) {
        void* card = nullptr; memcpy(&card, (char*)items + 0x20 + (size_t)i * 8, 8);
        if (!card) continue;
        char id[96], name[160];
        void* s10 = nullptr; memcpy(&s10, (char*)card + 0x10, 8);
        void* s18 = nullptr; memcpy(&s18, (char*)card + 0x18, 8);
        CopyStr(s10, id, sizeof(id));
        CopyStr(s18, name, sizeof(name));
        int f2C = 0, f44 = 0; unsigned char f30 = 0;
        memcpy(&f2C, (char*)card + 0x2C, 4);
        memcpy(&f44, (char*)card + 0x44, 4);
        memcpy(&f30, (char*)card + 0x30, 1);
        int rarity = 0; memcpy(&rarity, (char*)card + 0x28, 4);
        int elem = 0; memcpy(&elem, (char*)card + 0x40, 4);
        L("[%02d] id='%s' | name='%s' | rarity=%d int2C=%d bool30=%d elem=%d int44=%d",
          i, id, name, rarity, f2C, (int)f30, elem, f44);
    }
    L("done");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        char path[512];
        wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perkdump_%p.log", (void*)h);
        g_log = fopen(path, "w");
        L("attached");
        if (!Il2CppBind()) { L("bind failed"); return TRUE; }
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
