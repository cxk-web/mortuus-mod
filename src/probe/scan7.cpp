// scan7: find which component actually moves a zombie (NavMeshAgent / AIPath / RichAI / Rigidbody),
// and print its speed-related fields so the mod can zero them for a real freeze.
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
    BIND(field_get_offset); BIND(field_get_name); BIND(field_get_type);
    BIND(type_get_name); BIND(class_get_fields); BIND(method_get_name);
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
static const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, name, argc)) return m;
    return nullptr;
}
static std::string ClsName(void* o) {
    if (!o) return "null";
    Il2CppClass* k = g_api.object_get_class((Il2CppObject*)o);
    if (!k) return "?";
    const char* ns = g_api.class_get_namespace(k);
    const char* nm = g_api.class_get_name(k);
    return std::string(ns && *ns ? ns : "") + (ns && *ns ? "." : "") + (nm ? nm : "?");
}
// Component.GetComponent(Type) -> Component
static const MethodInfo* m_GetComponentType = nullptr;
static void* GetComp(void* comp, Il2CppObject* type) {
    if (!m_GetComponentType || !comp || !type) return nullptr;
    void* argv[1] = { type };
    return g_api.runtime_invoke(m_GetComponentType, comp, argv, nullptr);
}
static void DumpFields(void* obj) {
    Il2CppClass* k = g_api.object_get_class((Il2CppObject*)obj);
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c)) {
        void* it = nullptr;
        FieldInfo* f = nullptr;
        while ((f = g_api.class_get_fields(c, &it)) != nullptr) {
            const char* fn = g_api.field_get_name(f);
            const char* tn = g_api.type_get_name(g_api.field_get_type(f));
            int off = g_api.field_get_offset(f);
            if (off < 0x10) continue;
            std::string t = tn ? tn : "?";
            if (t == "System.Single") { float v = 0; memcpy(&v, (char*)obj + off, 4); if (v == 0.f) continue; L("    +0x%X %s float = %.3f", off, fn, v); }
            else if (t == "System.Boolean") { unsigned char v = 0; memcpy(&v, (char*)obj + off, 1); L("    +0x%X %s bool = %d", off, fn, (int)v); }
            else if (t == "System.Int32") { int v = 0; memcpy(&v, (char*)obj + off, 4); if (v == 0) continue; L("    +0x%X %s int = %d", off, fn, v); }
        }
        if (c == g_api.class_get_parent(c)) break;
    }
}
static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\scan7.log", "w");
    if (!g_log) return 0;
    L("== scan7 component probe ==");
    if (!Il2CppBind()) { L("bind failed"); fclose(g_log); FreeLibraryAndExitThread(g_self, 0); return 0; }
    g_api.thread_attach(g_api.domain_get());

    Il2CppClass* kObj = FindClass("UnityEngine", "Object");
    Il2CppClass* kComp = FindClass("UnityEngine", "Component");
    Il2CppClass* kbvz = FindClass("", "bvz");
    L("Object=%p Component=%p bvz=%p", (void*)kObj, (void*)kComp, (void*)kbvz);
    if (!kObj || !kbvz) { fclose(g_log); FreeLibraryAndExitThread(g_self, 0); return 0; }

    m_GetComponentType = FindMethod(kComp, "GetComponent", 1);
    L("Component.GetComponent(Type)=%p", (void*)m_GetComponentType);
    const MethodInfo* mFindAll = FindMethod(kObj, "FindObjectsOfTypeAll", 1);

    // collect zombies
    Il2CppObject* typeObj = p_type_get_object(p_class_get_type(kbvz));
    void* argv[1] = { typeObj };
    Il2CppObject* arr = g_api.runtime_invoke(mFindAll, nullptr, argv, nullptr);
    std::vector<void*> zs;
    if (arr) {
        int n = *(int*)((char*)arr + 0x18);
        void* items = *(void**)((char*)arr + 0x20);
        for (int i = 0; i < n && i < 40; ++i) { void* z = *(void**)((char*)items + (size_t)i * 8); if (z) zs.push_back(z); }
    }
    L("zombies=%zu", zs.size());
    if (zs.empty()) { fclose(g_log); FreeLibraryAndExitThread(g_self, 0); return 0; }

    // candidate movers
    struct Cand { const char* ns; const char* name; };
    Cand cands[] = {
        {"UnityEngine.AI", "NavMeshAgent"},
        {"Pathfinding", "AIPath"},
        {"Pathfinding", "RichAI"},
        {"Pathfinding", "AILerp"},
        {"Pathfinding", "Seeker"},
        {"UnityEngine", "Rigidbody"},
        {"UnityEngine", "CharacterController"},
        {"UnityEngine.AI", "NavMeshObstacle"},
        {"", "bnp"},
    };
    void* z0 = zs[0];
    for (auto& cd : cands) {
        Il2CppClass* k = FindClass(cd.ns, cd.name);
        if (!k) { L("class %s.%s : NOT FOUND", cd.ns, cd.name); continue; }
        Il2CppObject* t = p_type_get_object(p_class_get_type(k));
        void* comp = GetComp(z0, t);
        L("class %s.%s : %p -> component %s", cd.ns, cd.name, (void*)k, comp ? ClsName(comp).c_str() : "null");
        if (comp) {
            L("  fields of %s:", ClsName(comp).c_str());
            DumpFields(comp);
        }
    }

    // also: what other components sit on the zombie? try MonoBehaviour list via GetComponents on GameObject
    Il2CppClass* kGo = FindClass("UnityEngine", "GameObject");
    if (kGo) {
        const MethodInfo* mGetComponents = FindMethod(kGo, "GetComponents", 1);
        const MethodInfo* mGetTransform = FindMethod(kComp, "get_transform", 0);
        const MethodInfo* mGetGo = FindMethod(kComp, "get_gameObject", 0);
        L("GameObject.GetComponents(Type)=%p", (void*)mGetComponents);
        if (mGetComponents && mGetGo) {
            void* tr = g_api.runtime_invoke(mGetTransform, z0, nullptr, nullptr);
            void* go = tr ? g_api.runtime_invoke(mGetGo, (void*)tr, nullptr, nullptr) : nullptr;
            L("zombie transform=%p gameObject=%p", tr, go);
            if (go) {
                Il2CppClass* kMB = FindClass("UnityEngine", "MonoBehaviour");
                void* arr2 = nullptr;
                if (kMB) {
                    Il2CppObject* tmb = p_type_get_object(p_class_get_type(kMB));
                    void* a2[1] = { tmb };
                    arr2 = (void*)g_api.runtime_invoke(mGetComponents, go, a2, nullptr);
                }
                if (arr2) {
                    int n = *(int*)((char*)arr2 + 0x18);
                    void* items = *(void**)((char*)arr2 + 0x20);
                    L("  MonoBehaviours on zombie: %d", n);
                    for (int i = 0; i < n && i < 20; ++i) {
                        void* c = *(void**)((char*)items + (size_t)i * 8);
                        L("    [%d] %p %s", i, c, c ? ClsName(c).c_str() : "null");
                    }
                }
            }
        }
    }
    L("== done ==");
    fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
