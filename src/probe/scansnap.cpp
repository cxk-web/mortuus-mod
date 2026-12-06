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
    BIND(thread_attach); BIND(field_static_get_value); BIND(class_get_fields);
    BIND(field_get_offset); BIND(field_get_name); BIND(field_get_type); BIND(type_get_name);
    BIND(array_length); BIND(class_get_type); BIND(type_get_object); BIND(runtime_class_init);
    BIND(class_get_name); BIND(image_get_class_count); BIND(image_get_class);
    return g_missing == 0;
}
static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i)
        if (Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name)) return c;
    return nullptr;
}
static void* ReadStaticObj(Il2CppClass* c, const char* fname) {
    FieldInfo* f = nullptr; void* it = nullptr;
    while ((f = (FieldInfo*)g_api.class_get_fields(c, &it))) {
        const char* nm = g_api.field_get_name(f);
        if (nm && strcmp(nm, fname) == 0) { void* v = nullptr; g_api.field_static_get_value(f, &v); return v; }
    }
    return nullptr;
}
static int ListSize(void* list) {
    if (!list) return -1;
    void* items = *(void**)((char*)list + 0x10);
    if (!items) return -1;
    return g_api.array_length((Il2CppObject*)items);
}
static void* ListItem(void* list, int i) {
    void* items = *(void**)((char*)list + 0x10);
    return *(void**)((char*)items + 0x20 + 8 * i);
}
static bool LooksUseful(const char* n) {
    return n && (strstr(n, "Snapshot") || strcmp(n, "Save") == 0 || strstr(n, "Progress") || strstr(n, "Wallet"));
}
static void DumpInts(const char* label, Il2CppClass* c, void* obj, int depth) {
    if (!c || !obj) return;
    FieldInfo* f = nullptr; void* it = nullptr;
    int shown = 0;
    while ((f = (FieldInfo*)g_api.class_get_fields(c, &it))) {
        Il2CppType* t = (Il2CppType*)g_api.field_get_type(f);
        const char* tn = t ? g_api.type_get_name(t) : nullptr;
        const char* fn = g_api.field_get_name(f);
        size_t off = g_api.field_get_offset(f);
        if (!tn || !fn || off < 0x10 || off > 0x400) continue;
        if (strcmp(tn, "System.Int32") == 0) {
            int v = *(int*)((char*)obj + off);
            if (v > 20 && v < 5000000) { L("%s +0x%03zX %-22s = %d", label, off, fn, v); shown++; }
        }
    }
    if (shown == 0 && depth == 0) L("%s (no int in range)", label);
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH]; wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\snap_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!Il2CppBind()) { L("bind failed missing=%d", g_missing); return 1; }
    g_api.thread_attach(g_api.domain_get());
    L("bind ok");

    // UnityEngine.Object.FindObjectsOfTypeAll(Type)
    Il2CppClass* cObj = FindClass("UnityEngine", "Object");
    Il2CppClass* cType = FindClass("System", "Type");
    Il2CppClass* cArr = FindClass("System", "Array");
    const MethodInfo* mFind = g_api.class_get_method_from_name(cObj, "FindObjectsOfTypeAll", 1);
    L("Object=%p Type=%p Array=%p FindObjectsOfTypeAll=%p", (void*)cObj, (void*)cType, (void*)cArr, (void*)mFind);
    if (!mFind) return 1;

    size_t na = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &na);
    int classesScanned = 0;
    for (size_t a = 0; a < na; ++a) {
        Il2CppImage* img = (Il2CppImage*)g_api.assembly_get_image(asms[a]);
        int cc = g_api.image_get_class_count(img);
        for (int i = 0; i < cc && classesScanned < 4000; ++i) {
            Il2CppClass* c = g_api.image_get_class(img, i);
            if (!c) continue;
            const char* nm = g_api.class_get_name(c);
            if (!LooksUseful(nm)) continue;
            classesScanned++;
            Il2CppType* t = (Il2CppType*)g_api.class_get_type(c);
            if (!t) continue;
            Il2CppObject* tobj = g_api.type_get_object(t);
            if (!tobj) continue;
            Il2CppObject* exc = nullptr;
            void* args[1]; args[0] = tobj;
            Il2CppObject* arr = g_api.runtime_invoke(mFind, nullptr, args, &exc);
            if (!arr || exc) continue;
            int n = g_api.array_length(arr);
            if (n <= 0) continue;
            L("class %s -> %d instances", nm, n);
            for (int k = 0; k < n && k < 4; ++k) {
                void* inst = *(void**)((char*)arr + 0x20 + 8 * k);
                char lbl[96]; wsprintfA(lbl, "  %s[%d]", nm, k);
                DumpInts(lbl, c, inst, 0);
            }
        }
    }
    L("done classesScanned=%d", classesScanned);
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
