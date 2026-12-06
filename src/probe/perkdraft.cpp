// perkdraft.cpp - try the no-arg void methods of DungeonRoguelike and watch the offers list
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <windows.h>

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;
static void L(const char* fmt, ...) {
    if (!g_log) return;
    va_list a; va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a); fputc('\n', g_log); fflush(g_log);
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
    BIND(class_get_methods); BIND(method_get_param_count); BIND(method_get_name);
    BIND(method_get_return_type); BIND(type_get_name); BIND(object_get_class);
    BIND(class_get_name); BIND(class_instance_size); BIND(thread_attach);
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

static int Offers(void* inst) {
    if (!inst) return -1;
    void* lst = nullptr; memcpy(&lst, (char*)inst + 0x68, 8);
    if (!lst) return -2;
    int size = 0; memcpy(&size, (char*)lst + 0x18, 4);
    return size;
}

static DWORD WINAPI Worker(LPVOID) {
    Sleep(1200);
    g_api.thread_attach(g_api.domain_get());
    L("== perkdraft ==");
    Il2CppClass* c = FindCls("Brutalist.Dungeon", "DungeonRoguelike");
    if (!c) { L("no class"); return 0; }
    // find instances via UnityEngine.Object.FindObjectsOfTypeAll
    Il2CppClass* cObj = FindCls("UnityEngine", "Object");
    Il2CppClass* cType = FindCls("System", "Type");
    if (!cObj || !cType) { L("no unity object/type"); return 0; }
    const MethodInfo* mFind = g_api.class_get_method_from_name(cObj, "FindObjectsOfTypeAll", 1);
    const MethodInfo* mType = g_api.class_get_method_from_name(cType, "GetType", 1);
    L("FindObjectsOfTypeAll=%p GetType=%p", (void*)mFind, (void*)mType);
    if (!mFind || !mType) return 0;
    Il2CppObject* inst = nullptr;
    {
        const char* nm = "DungeonRoguelike";
        void* a[1] = { (void*)nm };
        Il2CppObject* exc = nullptr;
        Il2CppObject* r = g_api.runtime_invoke(mType, nullptr, a, &exc);
        L("GetType(%s) -> %p exc=%p", nm, (void*)r, (void*)exc);
        if (r) {
            void* a2[1] = { r };
            Il2CppObject* exc2 = nullptr;
            Il2CppObject* arr = g_api.runtime_invoke(mFind, nullptr, a2, &exc2);
            L("FindObjectsOfTypeAll -> %p exc=%p", (void*)arr, (void*)exc2);
            if (arr) {
                int len = g_api.array_length(arr);
                L("found %d instance(s)", len);
                if (len > 0) memcpy(&inst, (char*)arr + 0x20, 8);
            }
        }
    }
    if (!inst) { L("no instance"); return 0; }
    L("instance=%p offers=%d", inst, Offers(inst));

    const char* cand[] = { "rif", "rih", "ris", "riy", "rij", "rhw", "rgy", "rhh", "rhf", "rhd" };
    for (int i = 0; i < (int)(sizeof(cand) / sizeof(cand[0])); ++i) {
        const MethodInfo* m = g_api.class_get_method_from_name(c, cand[i], 0);
        if (!m) { L("%s(0) not found", cand[i]); continue; }
        Il2CppObject* exc = nullptr;
        g_api.runtime_invoke(m, inst, nullptr, &exc);
        Sleep(700);
        L("call %s() exc=%p offers=%d", cand[i], (void*)exc, Offers(inst));
        if (Offers(inst) > 0) { L("DRAFT STARTED by %s()", cand[i]); break; }
    }
    L("done");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        char path[512];
        wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perkdraft_%p.log", (void*)h);
        g_log = fopen(path, "w");
        L("attached");
        if (!Il2CppBind()) { L("bind failed"); return TRUE; }
        L("bind ok");
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
