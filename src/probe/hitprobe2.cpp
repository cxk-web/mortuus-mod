// hitprobe2: resolve the real damage handler by reading the static multicast
// delegates the game itself subscribes (bvz.bvee / bvz.bvef / bvv.bvch),
// then hook that handler's MethodInfo and log calls.
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <string>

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
    BIND(image_get_name); BIND(image_get_class_count); BIND(image_get_class);
    BIND(class_get_name); BIND(class_get_namespace); BIND(class_get_parent);
    BIND(class_from_name); BIND(object_get_class); BIND(thread_attach);
    BIND(class_get_field_from_name); BIND(class_get_method_from_name);
    BIND(runtime_invoke); BIND(field_static_get_value); BIND(field_static_set_value);
    BIND(class_instance_size); BIND(class_get_fields); BIND(field_get_offset);
    BIND(method_get_name); BIND(method_get_param_count); BIND(method_get_flags);
    BIND(field_get_name); BIND(field_get_type); BIND(type_get_name);
    return g_missing == 0;
}

static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        if (Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name)) return c;
    }
    return nullptr;
}
static FieldInfo* FindField(Il2CppClass* k, const char* name) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (FieldInfo* f = g_api.class_get_field_from_name(c, name)) return f;
    return nullptr;
}

// Il2CppDelegate: +0x10 method_ptr, +0x18 invoke_impl, +0x20 target, +0x28 method(MethodInfo*)
struct Del { void* method_ptr; void* invoke_impl; void* target; const MethodInfo* method; };

static const MethodInfo* g_mi[4] = { nullptr, nullptr, nullptr, nullptr };
static void* g_orig[4] = { nullptr, nullptr, nullptr, nullptr };
static long g_calls[4] = { 0, 0, 0, 0 };

template <int I> static void Hook(void* self, void* a0, void* a1, void* a2, const MethodInfo* m) {
    if (g_calls[I] < 30) {
        float amt = -1.f;
        if (a1 && !IsBadReadPtr((char*)a1 + 0x10, 4)) amt = *(float*)((char*)a1 + 0x10);
        L("HIT[%d] self=%p a0=%p a1=%p a2=%p dmg=%.2f", I, self, a0, a1, a2, amt);
    }
    ++g_calls[I];
    ((void(*)(void*, void*, void*, void*, const MethodInfo*))g_orig[I])(self, a0, a1, a2, m);
}
typedef void (*FH)(void*, void*, void*, void*, const MethodInfo*);
static FH g_f[4] = { Hook<0>, Hook<1>, Hook<2>, Hook<3> };

static void Inspect(const char* cls, const char* field) {
    Il2CppClass* k = FindClass("", cls);
    if (!k) { L("class %s missing", cls); return; }
    FieldInfo* f = FindField(k, field);
    if (!f) { L("field %s.%s missing", cls, field); return; }
    void* del = nullptr;
    g_api.field_static_get_value(f, &del);
    L("%s.%s delegate=%p", cls, field, del);
    if (!del || IsBadReadPtr(del, 0x40)) return;
    Del* d = (Del*)del;
    L("  method_ptr=%p target=%p method=%p", d->method_ptr, d->target, (void*)d->method);
    if (d->method) {
        const char* mn = g_api.method_get_name(d->method);
        Il2CppClass* dk = nullptr;
        L("  method name=%s params=%d", mn ? mn : "?", g_api.method_get_param_count(d->method));
        // hook it
        for (int i = 0; i < 4; ++i) {
            if (!g_mi[i]) {
                g_mi[i] = d->method;
                g_orig[i] = *(void**)d->method;
                void** slot = (void**)d->method;
                DWORD old = 0;
                if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) {
                    *slot = (void*)g_f[i];
                    VirtualProtect(slot, sizeof(void*), old, &old);
                    FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void*));
                    L("  HOOKED slot=%d orig=%p", i, g_orig[i]);
                }
                break;
            }
        }
    }
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH];
    wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\hitprobe2_%lu.log", (unsigned long)GetTickCount());
    g_log = fopen(path, "w");
    if (!g_log) { FreeLibraryAndExitThread(g_self, 0); return 0; }
    if (!Il2CppBind()) L("bind missing=%d", g_missing);
    g_api.thread_attach(g_api.domain_get());

    // dump every static delegate-ish field on bvz so we see the real names
    Il2CppClass* bvz = FindClass("", "bvz");
    if (bvz) {
        for (Il2CppClass* c = bvz; c; c = g_api.class_get_parent(c)) {
            FieldInfo** flds = (FieldInfo**)g_api.class_get_fields(c, nullptr);
            if (!flds) continue;
            for (int i = 0; i < 64; ++i) {
                FieldInfo* f = flds[i];
                const char* fn = g_api.field_get_name(f);
                if (!fn) break;
                const Il2CppType* t = g_api.field_get_type(f);
                const char* tn = t ? g_api.type_get_name(t) : "?";
                void* v = nullptr;
                g_api.field_static_get_value(f, &v);
                L("static %s : %s = %p", fn, tn ? tn : "?", v);
            }
        }
    }
    Inspect("bvz", "bvee");
    Inspect("bvz", "bvef");
    Inspect("bvv", "bvch");

    for (int i = 0; i < 4000; ++i) {
        Sleep(100);
        if ((i % 100) == 0) L("tick i=%d calls=%ld,%ld,%ld,%ld", i, g_calls[0], g_calls[1], g_calls[2], g_calls[3]);
    }
    for (int i = 0; i < 4; ++i) {
        if (!g_mi[i]) continue;
        void** slot = (void**)g_mi[i]; DWORD old = 0;
        VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
        *slot = g_orig[i];
        VirtualProtect(slot, sizeof(void*), old, &old);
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
