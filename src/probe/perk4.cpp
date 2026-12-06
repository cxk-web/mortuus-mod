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
    BIND(thread_attach); BIND(object_get_class); BIND(class_get_field_from_name);
    BIND(field_get_offset); BIND(field_static_get_value); BIND(field_static_set_value);
    BIND(array_length); BIND(string_chars); BIND(class_get_type); BIND(type_get_object);
    BIND(class_get_name);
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
    if (!oc || !k) return nullptr;
    const MethodInfo* m = g_api.class_get_method_from_name(oc, "FindObjectsOfTypeAll", 1);
    if (!m) return nullptr;
    Il2CppObject* typeObj = g_api.type_get_object(g_api.class_get_type(k));
    if (!typeObj) return nullptr;
    void* argv[1] = { typeObj };
    Il2CppObject* exc = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(m, nullptr, argv, &exc);
    if (!r) return nullptr;
    if (g_api.array_length(r) <= 0) return nullptr;
    return *(void**)((char*)r + 0x20);
}

static void* ItemAt(void* list, int i) {
    if (!list) return nullptr;
    void* items = *(void**)((char*)list + 0x10);
    if (!items) return nullptr;
    int n = g_api.array_length((Il2CppObject*)items);
    if (i < 0 || i >= n) return nullptr;
    return *(void**)((char*)items + 0x20 + i * 8);
}

static const char* StrOf(void* s) {
    static char buf[256];
    buf[0] = 0;
    if (!s) return buf;
    uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return buf;
    int i = 0;
    while (c[i] && i < 250) { buf[i] = (char)(c[i] < 128 ? c[i] : '?'); i++; }
    buf[i] = 0;
    return buf;
}

static void* g_objClass = nullptr;

static const char* MsgOf(void* exc) {
    if (!exc || !g_objClass) return "(none)";
    const MethodInfo* ts = g_api.class_get_method_from_name((Il2CppClass*)g_objClass, "ToString", 0);
    if (!ts) return "(no ToString)";
    Il2CppObject* e2 = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(ts, exc, nullptr, &e2);
    if (!r) return "(null string)";
    return StrOf(r);
}

static void* g_inst = nullptr;
static void* g_card = nullptr;
static Il2CppClass* g_kR = nullptr;

static void Try(const char* nm) {
    const MethodInfo* m = g_api.class_get_method_from_name(g_kR, nm, 1);
    if (!m) { L("%s: method missing", nm); return; }
    void* argv[1] = { g_card };
    Il2CppObject* exc = nullptr;
    g_api.runtime_invoke(m, g_inst, argv, &exc);
    void* ol = *(void**)((char*)g_inst + 0x68);
    int cnt = ol ? g_api.array_length((Il2CppObject*)ol) : -1;
    L("%s(card): exc=%p msg='%s' offers=%d", nm, (void*)exc, MsgOf(exc), cnt);
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH];
    wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perk4_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!g_log) return 0;
    L("bind=%d missing=%d", Il2CppBind() ? 1 : 0, g_missing);
    g_api.thread_attach(g_api.domain_get());
    g_objClass = FindClass("System", "Object");

    Il2CppClass* kPool = FindClass("", "bnb");
    g_kR = FindClass("Brutalist.Dungeon", "DungeonRoguelike");
    g_inst = FindFirst(g_kR);
    L("pool=%p roguelike=%p inst=%p", (void*)kPool, (void*)g_kR, g_inst);
    if (!kPool || !g_inst) { L("nothing to do"); goto finish; }

    {
        FieldInfo* f = g_api.class_get_field_from_name(kPool, "bror");
        void* lst = nullptr;
        if (f) g_api.field_static_get_value(f, &lst);
        g_card = ItemAt(lst, 0);
        L("card[0]=%p name='%s'", g_card, g_card ? StrOf(*(void**)((char*)g_card + 0x10)) : "");
    }
    if (!g_card) { L("no card"); goto finish; }

    Try("rhm"); Sleep(120);
    Try("rhn"); Sleep(120);
    Try("rho"); Sleep(120);
    Try("rhp"); Sleep(120);
    Try("rhq"); Sleep(120);
    Try("rhr"); Sleep(120);
    L("survived all");
finish:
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
