// scan6: safe singleton discovery through System.Type + Object.FindObjectsOfTypeAll.
#include "il2cpp_api.h"
#include <stdio.h>
#include <string>
#include <vector>

Il2CppApi g_api{};
static Il2CppType* (*p_class_get_type)(Il2CppClass*) = nullptr;
static Il2CppObject* (*p_type_get_object)(const Il2CppType*) = nullptr;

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
    BIND(class_instance_size); BIND(array_length); BIND(class_is_valuetype);
    BIND(class_from_il2cpp_type); BIND(field_get_offset); BIND(field_get_name);
    BIND(field_get_type); BIND(field_get_flags); BIND(class_get_fields);
    BIND(method_get_name); BIND(method_get_param_count); BIND(string_length);
    if (!BindFn(p_class_get_type, "il2cpp_class_get_type")) { L("MISSING class_get_type"); g_missing++; }
    if (!BindFn(p_type_get_object, "il2cpp_type_get_object")) { L("MISSING type_get_object"); g_missing++; }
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
static const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, name, argc)) return m;
    return nullptr;
}
static std::string ClsName(void* o) {
    if (!o) return "null";
    Il2CppClass* k = g_api.object_get_class((Il2CppObject*)o);
    if (!k) return "?";
    const char* n = g_api.class_get_name(k);
    const char* ns = g_api.class_get_namespace(k);
    return (ns && *ns) ? std::string(ns) + "." + n : std::string(n);
}
static Il2CppClass* kObj = nullptr;
static const MethodInfo* mFindAllByType = nullptr;     // FindObjectsOfTypeAll(Type)
static const MethodInfo* mFindByType = nullptr;        // FindObjectsOfType(Type)

static std::vector<void*> FindAll(Il2CppClass* k, bool inactiveToo) {
    std::vector<void*> out;
    if (!k || !kObj) return out;
    const Il2CppType* t = p_class_get_type(k);
    if (!t) { L("  class_get_type(%p) null", (void*)k); return out; }
    Il2CppObject* typeObj = p_type_get_object(t);
    if (!typeObj) { L("  type_get_object null"); return out; }
    const MethodInfo* m = inactiveToo ? mFindAllByType : mFindByType;
    void* argv[1] = { typeObj };
    Il2CppObject* exc = nullptr;
    Il2CppObject* arr = g_api.runtime_invoke(m, nullptr, argv, &exc);
    if (exc) L("  invoke threw");
    if (!arr) { L("  result null"); return out; }
    int32_t len = 0; memcpy(&len, (char*)arr + 0x18, 4);
    for (int32_t i = 0; i < len; ++i) {
        void* item = nullptr; memcpy(&item, (char*)arr + 0x20 + (size_t)i * 8, 8);
        if (item) out.push_back(item);
    }
    return out;
}

static void Probe() {
    g_log = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\scan9.log", "w");
    if (!g_log) return;
    L("== scan9 transform ==");
    Il2CppBind();
    Il2CppClass* zc = FindClass("", "bvz");
    Il2CppClass* comp = FindClass("UnityEngine", "Component");
    kObj = FindClass("UnityEngine", "Object");
    Il2CppClass* trc = FindClass("UnityEngine", "Transform");
    L("bvz=%p comp=%p obj=%p tr=%p", (void*)zc, (void*)comp, (void*)kObj, (void*)trc);
    mFindAllByType = FindMethod(kObj, "FindObjectsOfTypeAll", 1);
    auto zs = FindAll(zc, true);
    L("zombies=%zu", zs.size());
    if (zs.empty()) return;
    void* z0 = zs[0];
    L("z0=%p class=%s", z0, ClsName(z0).c_str());
    const MethodInfo* mgt = FindMethod(comp, "get_transform", 0);
    L("get_transform=%p", (void*)mgt);
    if (mgt) {
        Il2CppObject* exc = nullptr;
        Il2CppObject* t = g_api.runtime_invoke(mgt, z0, nullptr, &exc);
        L("  invoke -> %p exc=%p class=%s", (void*)t, (void*)exc, t ? ClsName(t).c_str() : "-");
        if (t) {
            const MethodInfo* mgp = FindMethod(trc, "get_position", 0);
            L("  get_position=%p", (void*)mgp);
            if (mgp) {
                Il2CppObject* r = g_api.runtime_invoke(mgp, t, nullptr, nullptr);
                L("  pos obj=%p", (void*)r);
                if (r) { float* f = (float*)((char*)r + 0x10); L("  pos=(%.2f,%.2f,%.2f)", f[0], f[1], f[2]); }
            }
            const MethodInfo* msp = FindMethod(trc, "set_position", 1);
            L("  set_position=%p", (void*)msp);
        }
    }
    // also try GetComponent with Transform type
    const MethodInfo* mgc = FindMethod(comp, "GetComponent", 1);
    if (mgc && trc) {
        Il2CppType* tt = g_api.class_get_type(trc);
        Il2CppObject* to = tt ? g_api.type_get_object(tt) : nullptr;
        L("  getcomponent=%p typeObj=%p", (void*)mgc, (void*)to);
        if (to) { void* argv[1] = { to }; Il2CppObject* exc2 = nullptr; Il2CppObject* c2 = g_api.runtime_invoke(mgc, z0, argv, &exc2); L("  -> %p exc=%p", (void*)c2, (void*)exc2); }
    }
    L("== scan9 done ==");
    fclose(g_log); g_log = nullptr;
}
BOOL WINAPI DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(h); g_self = h; CreateThread(nullptr, 0, (LPTHREAD_START_ROUTINE)+[](LPVOID)->DWORD { Probe(); return 0; }, nullptr, 0, nullptr); }
    return TRUE;
}