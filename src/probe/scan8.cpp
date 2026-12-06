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
    g_log = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\scan8.log", "w");
    if (!g_log) return;
    L("== scan8 components ==");
    Il2CppBind();
    Il2CppClass* zc = FindClass("", "bvz");
    L("bvz=%p", (void*)zc);
    if (!zc) return;
    Il2CppClass* comp = FindClass("UnityEngine", "Component");
    kObj = FindClass("UnityEngine", "Object");
    L("Component=%p Object=%p", (void*)comp, (void*)kObj);
    mFindAllByType = FindMethod(kObj, "FindObjectsOfTypeAll", 1);
    const MethodInfo* mGetComp = FindMethod(comp, "GetComponent", 1);
    L("FindAll=%p GetComponent=%p", (void*)mFindAllByType, (void*)mGetComp);
    auto zs = FindAll(zc, true);
    L("zombies=%zu", zs.size());
    if (zs.empty() || !mGetComp) return;
    void* z0 = zs[0];
    L("z0=%p class=%s", z0, ClsName(z0).c_str());
    const char* names[] = { "Rigidbody", "Animator", "NavMeshAgent", "AIPath", "RichAI",
                            "CharacterController", "NetworkTransform", "CapsuleCollider" };
    for (int i = 0; i < 8; ++i) {
        Il2CppString* s = g_api.string_new(names[i]);
        void* argv[1] = { s };
        Il2CppObject* exc = nullptr;
        Il2CppObject* c = g_api.runtime_invoke(mGetComp, z0, argv, &exc);
        if (exc) L("  %-18s -> threw", names[i]);
        else if (c) L("  %-18s -> %p class=%s", names[i], (void*)c, ClsName(c).c_str());
        else L("  %-18s -> null", names[i]);
    }
    Il2CppClass* k0 = g_api.object_get_class((Il2CppObject*)z0);
    void* it = nullptr; const MethodInfo* m;
    while (k0 && (m = g_api.class_get_methods(k0, &it))) {
        const char* mn = g_api.method_get_name(m);
        if (mn && strncmp(mn, "get_", 4) != 0 && strncmp(mn, "set_", 4) != 0)
            L("  M %s/%d", mn, g_api.method_get_param_count(m));
    }
    L("== scan8 done ==");
    if (g_log) fclose(g_log);
    g_log = nullptr;
}
BOOL WINAPI DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(h); g_self = h; CreateThread(nullptr, 0, (LPTHREAD_START_ROUTINE)+[](LPVOID)->DWORD { Probe(); return 0; }, nullptr, 0, nullptr); }
    return TRUE;
}