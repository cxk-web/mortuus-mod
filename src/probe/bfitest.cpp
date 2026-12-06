#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>

Il2CppApi g_api{};
static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;
static void L(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}
template <typename T> static bool BindFn(T& fn, const char* name) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    fn = ga ? (T)GetProcAddress(ga, name) : nullptr;
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("MISSING il2cpp_" #n); g_missing++; } } while (0)
bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(class_from_name); BIND(class_get_method_from_name); BIND(runtime_invoke);
    BIND(thread_attach); BIND(class_get_fields); BIND(field_get_offset);
    BIND(field_get_name); BIND(field_get_type); BIND(type_get_name);
    BIND(array_length); BIND(class_get_type); BIND(type_get_object);
    return g_missing == 0;
}
static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i)
        if (Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name)) return c;
    return nullptr;
}
static size_t FieldOff(Il2CppClass* c, const char* want, const char* wantType) {
    FieldInfo* f = nullptr; void* it = nullptr;
    while ((f = (FieldInfo*)g_api.class_get_fields(c, &it))) {
        const char* nm = g_api.field_get_name(f);
        if (!nm || strcmp(nm, want) != 0) continue;
        Il2CppType* t = (Il2CppType*)g_api.field_get_type(f);
        const char* tn = t ? g_api.type_get_name(t) : nullptr;
        if (wantType && tn && strcmp(tn, wantType) != 0) continue;
        return g_api.field_get_offset(f);
    }
    return 0;
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH]; wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\bfi_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!Il2CppBind()) { L("bind failed missing=%d", g_missing); return 1; }
    g_api.thread_attach(g_api.domain_get());
    L("bind ok");

    Il2CppClass* cObj = FindClass("UnityEngine", "Object");
    Il2CppClass* cBfi = FindClass("", "bfi");
    const MethodInfo* mFind = g_api.class_get_method_from_name(cObj, "FindObjectsOfTypeAll", 1);
    L("Object=%p bfi=%p Find=%p", (void*)cObj, (void*)cBfi, (void*)mFind);
    if (!cBfi || !mFind) return 1;

    Il2CppType* t = (Il2CppType*)g_api.class_get_type(cBfi);
    Il2CppObject* tobj = t ? g_api.type_get_object(t) : nullptr;
    Il2CppObject* exc = nullptr; void* args[1]; args[0] = tobj;
    Il2CppObject* arr = g_api.runtime_invoke(mFind, nullptr, args, &exc);
    int n = arr ? g_api.array_length(arr) : -1;
    L("bfi instances=%d exc=%p", n, (void*)exc);
    if (n <= 0) { L("no bfi"); fclose(g_log); g_log = nullptr; FreeLibraryAndExitThread(g_self, 0); return 0; }

    void* o = *(void**)((char*)arr + 0x20);
    size_t oInf = FieldOff(cBfi, "InfinitePoints", "System.Boolean");
    size_t oStart = FieldOff(cBfi, "StartingPoints", "System.Int32");
    size_t oHit = FieldOff(cBfi, "PointsPerHit", "System.Int32");
    size_t oKill = FieldOff(cBfi, "PointsPerKill", "System.Int32");
    size_t oHead = FieldOff(cBfi, "PointsPerHeadshotKill", "System.Int32");
    L("offsets: inf=0x%zX start=0x%zX hit=0x%zX kill=0x%zX head=0x%zX", oInf, oStart, oHit, oKill, oHead);
    L("before: inf=%d start=%d hit=%d kill=%d head=%d",
      oInf ? (int)*(unsigned char*)((char*)o + oInf) : -1,
      oStart ? *(int*)((char*)o + oStart) : -1,
      oHit ? *(int*)((char*)o + oHit) : -1,
      oKill ? *(int*)((char*)o + oKill) : -1,
      oHead ? *(int*)((char*)o + oHead) : -1);

    if (oInf) *(unsigned char*)((char*)o + oInf) = 1;
    if (oHit) *(int*)((char*)o + oHit) = 500;
    if (oKill) *(int*)((char*)o + oKill) = 5000;
    if (oHead) *(int*)((char*)o + oHead) = 5000;
    L("after: inf=%d hit=%d kill=%d head=%d",
      oInf ? (int)*(unsigned char*)((char*)o + oInf) : -1,
      oHit ? *(int*)((char*)o + oHit) : -1,
      oKill ? *(int*)((char*)o + oKill) : -1,
      oHead ? *(int*)((char*)o + oHead) : -1);
    L("done");
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
