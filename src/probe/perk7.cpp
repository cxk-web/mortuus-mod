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
    BIND(class_from_name); BIND(class_get_method_from_name); BIND(runtime_invoke);
    BIND(thread_attach); BIND(array_length); BIND(class_get_type); BIND(type_get_object);
    BIND(string_chars); BIND(class_get_field_from_name); BIND(field_get_offset);
    BIND(field_static_get_value); BIND(field_static_set_value); BIND(class_get_name);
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

static void* FindFirst(Il2CppClass* k) {
    Il2CppClass* oc = FindClass("UnityEngine", "Object");
    const MethodInfo* m = g_api.class_get_method_from_name(oc, "FindObjectsOfTypeAll", 1);
    Il2CppObject* t = g_api.type_get_object(g_api.class_get_type(k));
    void* argv[1] = { t };
    Il2CppObject* e = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(m, nullptr, argv, &e);
    if (!r || g_api.array_length(r) <= 0) return nullptr;
    return *(void**)((char*)r + 0x20);
}

static int Offers(void* inst) {
    if (!inst) return -1;
    void* lst = nullptr; memcpy(&lst, (char*)inst + 0x68, 8);
    if (!lst) return -2;
    int size = 0; memcpy(&size, (char*)lst + 0x18, 4);
    return size;
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH];
    wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perk7_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!g_log) return 0;
    L("bind=%d missing=%d", Il2CppBind() ? 1 : 0, g_missing);
    g_api.thread_attach(g_api.domain_get());

    Il2CppClass* kR = FindClass("Brutalist.Dungeon", "DungeonRoguelike");
    void* inst = FindFirst(kR);
    L("inst=%p offers=%d", inst, Offers(inst));

    FieldInfo* fAuto = g_api.class_get_field_from_name(kR, "AutoDraft");
    FieldInfo* fLeft = g_api.class_get_field_from_name(kR, "DraftLeft");
    FieldInfo* fAfter = g_api.class_get_field_from_name(kR, "ForceAfter");
    FieldInfo* fDelay = g_api.class_get_field_from_name(kR, "DraftDelay");
    L("fields AutoDraft=%p DraftLeft=%p ForceAfter=%p DraftDelay=%p",
      (void*)fAuto, (void*)fLeft, (void*)fAfter, (void*)fDelay);

    if (fAuto) { unsigned char one = 1; g_api.field_static_set_value(fAuto, &one); }
    if (fAfter) { float z = 0.f; g_api.field_static_set_value(fAfter, &z); }
    if (fLeft) { float z = 0.f; g_api.field_static_set_value(fLeft, &z); }
    L("wrote AutoDraft=1 ForceAfter=0 DraftLeft=0");

    for (int i = 0; i < 20; i++) {
        Sleep(500);
        void* in2 = FindFirst(kR);
        L("t=%.1fs inst=%p offers=%d", (i + 1) * 0.5, in2, Offers(in2));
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
