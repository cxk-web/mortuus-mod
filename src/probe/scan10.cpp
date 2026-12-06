// scan10: dump NetPlayer + weapon-ish instance fields with values, to locate
// magazine / reserve ammo fields that we can lock.
#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <vector>

Il2CppApi g_api{};
static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;
static Il2CppType* (*p_class_get_type)(Il2CppClass*) = nullptr;
static Il2CppObject* (*p_type_get_object)(const Il2CppType*) = nullptr;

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
    BIND(class_get_field_from_name); BIND(class_get_method_from_name); BIND(runtime_invoke);
    BIND(field_static_get_value); BIND(field_static_set_value); BIND(field_get_value);
    BIND(class_instance_size); BIND(class_get_fields); BIND(field_get_offset);
    BIND(field_get_name); BIND(field_get_type); BIND(type_get_name);
    BIND(method_get_name); BIND(method_get_param_count); BIND(array_length);
    if (!BindFn(p_class_get_type, "il2cpp_class_get_type")) { L("MISSING class_get_type"); return false; }
    if (!BindFn(p_type_get_object, "il2cpp_type_get_object")) { L("MISSING type_get_object"); return false; }
    return true;
}
static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i)
        if (Il2CppClass* c = g_api.class_from_name(g_api.assembly_get_image(asms[i]), ns, name)) return c;
    return nullptr;
}
typedef Il2CppObject* (*FindAllFn)(Il2CppType*);
static Il2CppObject* ObjArr;  // unused

static void DumpInstance(const char* label, void* o) {
    if (!o) return;
    Il2CppClass* k = g_api.object_get_class((Il2CppObject*)o);
    L("== %s %p class=%s size=%d", label, o, g_api.class_get_name(k), g_api.class_instance_size(k));
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c)) {
        void* iter = nullptr;
        FieldInfo* f = nullptr;
        while ((f = g_api.class_get_fields(c, &iter)) != nullptr) {
            int off = g_api.field_get_offset(f);
            const char* fn = g_api.field_get_name(f);
            const Il2CppType* t = g_api.field_get_type(f);
            const char* tn = t ? g_api.type_get_name(t) : "?";
            if (!fn || off < 0x10 || off > 0x300) continue;
            char val[64] = "";
            if (tn) {
                if (!strcmp(tn, "System.Int32")) { int v = *(int*)((char*)o + off); snprintf(val, 64, "%d", v); }
                else if (!strcmp(tn, "System.Single")) { float v = *(float*)((char*)o + off); snprintf(val, 64, "%.2f", v); }
                else if (!strcmp(tn, "System.Byte")) { snprintf(val, 64, "%u", (unsigned)*(unsigned char*)((char*)o + off)); }
                else if (!strcmp(tn, "System.Boolean")) { snprintf(val, 64, "%d", (int)*(unsigned char*)((char*)o + off)); }
                else if (!strcmp(tn, "System.String")) {
                    void* sp = *(void**)((char*)o + off);
                    if (sp) { Il2CppString* s = (Il2CppString*)sp; if (g_api.string_length && g_api.string_chars) {
                        int n = g_api.string_length(s); wchar_t buf[64]{}; int m = n < 32 ? n : 32;
                        memcpy(buf, g_api.string_chars(s), m * 2); char u8[128]{}; WideCharToMultiByte(CP_UTF8, 0, buf, m, u8, 127, nullptr, nullptr); snprintf(val, 64, "\"%s\"", u8); } }
                } else snprintf(val, 64, "0x%llx", (unsigned long long)*(void**)((char*)o + off));
            }
            L("  +0x%03X %-28s %-22s %s", off, fn, tn ? tn : "?", val);
        }
    }
}

typedef Il2CppObject* (*FindAllSignature)(Il2CppType*);
static Il2CppClass* g_objClass = nullptr;
static void* g_mFindAll = nullptr;

static std::vector<void*> FindAllOf(Il2CppClass* k) {
    std::vector<void*> out;
    if (!g_mFindAll || !k) return out;
    Il2CppType* t = p_class_get_type(k);
    if (!t) return out;
    Il2CppObject* typeObj = p_type_get_object(t);
    if (!typeObj) return out;
    void* args[1] = { typeObj };
    Il2CppObject* res = nullptr;
    g_api.runtime_invoke((const MethodInfo*)g_mFindAll, nullptr, args, (Il2CppObject**)&res);
    if (!res || !g_api.array_length) return out;
    int n = g_api.array_length(res);
    for (int i = 0; i < n; ++i) {
        void* item = *(void**)((char*)res + 0x20 + i * 8);
        if (item) out.push_back(item);
    }
    return out;
}

static DWORD WINAPI Worker(LPVOID) {
    char path[MAX_PATH];
    wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\scan10_%lu.log", (unsigned long)GetTickCount());
    g_log = fopen(path, "w");
    if (!g_log) { FreeLibraryAndExitThread(g_self, 0); return 0; }
    Il2CppBind();
    g_api.thread_attach(g_api.domain_get());
    g_objClass = FindClass("UnityEngine", "Object");
    if (g_objClass) {
        const MethodInfo* m = g_api.class_get_method_from_name(g_objClass, "FindObjectsOfTypeAll", 1);
        if (m) { g_mFindAll = *(void**)m; L("FindObjectsOfTypeAll=%p", g_mFindAll); }
    }
    for (int round = 0; round < 20; ++round) {
        Il2CppClass* np = FindClass("Brutalist.Net", "NetPlayer");
        if (!np) np = FindClass("", "NetPlayer");
        if (np) {
            auto v = FindAllOf(np);
            L("round %d: NetPlayer count=%zu", round, v.size());
            if (!v.empty()) { DumpInstance("NetPlayer", v[0]); break; }
        } else L("NetPlayer class missing");
        Sleep(1000);
    }
    // also dump the gun controller and any object referenced from it
    Il2CppClass* blq = FindClass("", "blq");
    if (blq) { auto v = FindAllOf(blq); if (!v.empty()) DumpInstance("blq", v[0]); }
    L("done");
    fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h; DisableThreadLibraryCalls(h);
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
