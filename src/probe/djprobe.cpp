// Is the double-jump settings object (bu +0x98) null until the perk is applied properly?
// Read the er -> bu -> per-feature settings chain before and after bnb.crz("doublejump").
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <vector>

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;
static void L(const char* fmt, ...) {
    if (!g_log) return;
    char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, b);
    fflush(g_log);
}
template <typename T> static bool BindFn(T& fn, const char* name) {
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    fn = ga ? (T)GetProcAddress(ga, name) : nullptr;
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("MISSING il2cpp_" #n); g_missing++; } } while (0)

Il2CppApi g_api{};
bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image); BIND(class_from_name);
    BIND(class_get_method_from_name); BIND(runtime_invoke); BIND(object_get_class);
    BIND(class_get_name); BIND(array_length); BIND(string_new); BIND(class_get_field_from_name);
    BIND(field_static_get_value);
    return g_missing == 0;
}

static Il2CppClass* Find(const char* ns, const char* nm) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(asms[i]);
        Il2CppClass* k = g_api.class_from_name(img, ns, nm);
        if (k) return k;
    }
    return nullptr;
}

static void* StaticListFirst(Il2CppClass* k, const char* field) {
    if (!k) return nullptr;
    FieldInfo* f = g_api.class_get_field_from_name(k, field);
    if (!f) return nullptr;
    void* lst = nullptr; g_api.field_static_get_value(f, &lst);
    if (!lst) return nullptr;
    void* items = nullptr; int size = 0;
    memcpy(&items, (char*)lst + 0x10, 8);
    memcpy(&size, (char*)lst + 0x18, 4);
    if (!items || size <= 0) return nullptr;
    void* o = nullptr; memcpy(&o, (char*)items + 0x20, 8);
    return o;
}

static void* G_unused = nullptr;

static void Report(const char* tag, void* er) {
    if (!er) { L("%s: no er instance", tag); return; }
    void* bu = nullptr; memcpy(&bu, (char*)er + 0x38, 8);
    L("%s: er=%p bu=%p", tag, er, bu);
    if (!bu) return;
    // bu layout: +0x68 bn(camera) ... in order; DoubleJumpStyle is +0x40 and its settings object sits in the
    // 0x68..0xD8 block. Print the whole block so we can see which pointer is null.
    for (int off = 0x68; off <= 0xD8; off += 8) {
        void* p = nullptr; memcpy(&p, (char*)bu + off, 8);
        L("   bu+0x%02X = %p", off, p);
    }
}

static DWORD WINAPI Worker(void*) {
    Il2CppClass* er = Find("", "er");
    L("er class=%p", (void*)er);
    void* inst = StaticListFirst(er, "All");
    if (!inst) {
        // fall back: any static list on the class
        L("er.All missing; trying FindObjectsOfType");
    }
    Report("before", inst);

    Il2CppClass* pool = Find("", "bnb");
    const MethodInfo* crz = pool ? g_api.class_get_method_from_name(pool, "crz", 1) : nullptr;
    L("bnb=%p crz=%p", (void*)pool, (void*)crz);
    if (crz && g_api.string_new) {
        Il2CppString* sid = g_api.string_new("doublejump");
        void* argv[1] = { sid };
        Il2CppObject* exc = nullptr;
        g_api.runtime_invoke(crz, nullptr, argv, &exc);
        L("crz('doublejump') exc=%p", (void*)exc);
        Sleep(300);
        Report("after", inst);
    }
    L("done");
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) {
        g_self = h; DisableThreadLibraryCalls(h);
        char p[256];
        wsprintfA(p, "D:\\deepseek\\other\\mortuus_mod\\out\\djprobe_%p.log", (void*)h);
        g_log = fopen(p, "w");
        Il2CppBind();
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
