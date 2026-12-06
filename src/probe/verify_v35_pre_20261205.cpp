#include "il2cpp_api.h"
#include <stdio.h>
#include <string.h>
#include <string>

Il2CppApi g_api{};
static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;

static HMODULE Asm() { return GetModuleHandleA("GameAssembly.dll"); }
template <typename T> static bool BindFn(T& fn, const char* n) { fn = (T)(void*)GetProcAddress(Asm(), n); return fn != nullptr; }
#define BIND(n) BindFn(g_api.n, "il2cpp_" #n)

bool Il2CppBind() {
    if (!Asm()) return false;
    bool ok = true;
    ok &= BIND(domain_get); ok &= BIND(domain_get_assemblies); ok &= BIND(assembly_get_image);
    ok &= BIND(class_from_name); ok &= BIND(class_get_parent);
    ok &= BIND(class_get_field_from_name); ok &= BIND(class_get_method_from_name);
    ok &= BIND(field_static_get_value); ok &= BIND(object_get_class);
    ok &= BIND(runtime_invoke); ok &= BIND(thread_attach);
    ok &= BIND(array_length); ok &= BIND(string_chars); ok &= BIND(string_new);
    ok &= BIND(class_get_type); ok &= BIND(type_get_object);
    return ok;
}

static void L(const char* fmt, ...) {
    char b[2048]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
    if (g_log) { fprintf(g_log, "%s\n", b); fflush(g_log); }
}

static Il2CppClass* FC(const char* ns, const char* nm) {
    size_t n = 0; const Il2CppAssembly** a = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i)
        if (Il2CppClass* k = g_api.class_from_name(g_api.assembly_get_image(a[i]), ns, nm)) return k;
    return nullptr;
}
static const MethodInfo* FM(Il2CppClass* k, const char* nm, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, nm, argc)) return m;
    return nullptr;
}
static FieldInfo* FF(Il2CppClass* k, const char* nm) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (FieldInfo* f = g_api.class_get_field_from_name(c, nm)) return f;
    return nullptr;
}
static std::string RdStr(void* s) {
    if (!s || IsBadReadPtr(s, 0x18)) return "";
    uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return "";
    std::string o;
    for (int i = 0; i < 120 && c[i]; ++i) o.push_back(c[i] < 128 ? (char)c[i] : '?');
    return o;
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("C:\\Users\\cxk\\Desktop\\mortuus\\out\\verify_v35_pre.log", "w");
    if (!Il2CppBind()) goto bye;
    g_api.thread_attach(g_api.domain_get());
    {
        // 1. Check xe.jfi / DungeonWaves.odk / odj / odt
        Il2CppClass* cDw = FC("Brutalist.Dungeon", "DungeonWaves");
        Il2CppClass* cXe = FC("", "xe");
        Il2CppClass* cBub = FC("", "bub");
        Il2CppClass* cBwl = FC("", "bwl");
        Il2CppClass* cBvl = FC("", "bvl");
        Il2CppClass* cBz = FC("", "bz");
        Il2CppClass* cObj = FC("UnityEngine", "Object");
        const MethodInfo* mFind = cObj ? FM(cObj, "FindObjectsOfTypeAll", 1) : nullptr;
        const MethodInfo* mOdk = cDw ? FM(cDw, "odm", 1) : nullptr;
        const MethodInfo* mOdj = cDw ? FM(cDw, "odl", 2) : nullptr;
        const MethodInfo* mOdt = cDw ? FM(cDw, "odv", 1) : nullptr;
        const MethodInfo* mJfi = cXe ? FM(cXe, "jfk", 1) : nullptr;
        const MethodInfo* mBubSpawn = cBub ? FM(cBub, "Spawn", 10) : nullptr;
        const MethodInfo* mBwlSpawn = cBwl ? FM(cBwl, "Spawn", 7) : nullptr;
        const MethodInfo* mBwlVle = cBwl ? FM(cBwl, "vlg", 4) : nullptr;
        const MethodInfo* mBvlUyl = cBvl ? FM(cBvl, "uyn", 4) : nullptr;
        const MethodInfo* mBvlHgm = cBvl ? FM(cBvl, "dvn", 6) : nullptr;
        const MethodInfo* mBzLrc = cBz ? FM(cBz, "cxj", 2) : nullptr;
        L("[METHODS] odm=%p odl=%p odv=%p jfk=%p bub.Spawn=%p bwl.Spawn=%p bwl.vlg=%p bvl.uyn=%p bvl.dvn=%p bz.cxj=%p",
          (void*)mOdk, (void*)mOdj, (void*)mOdt, (void*)mJfi, (void*)mBubSpawn, (void*)mBwlSpawn, (void*)mBwlVle, (void*)mBvlUyl, (void*)mBvlHgm, (void*)mBzLrc);

        // Call xe.jfk and DungeonWaves.odl directly
        typedef float(__cdecl* FnJfi)(int, const MethodInfo*);
        typedef int(__cdecl* FnOdj)(int, int, const MethodInfo*);
        FnJfi fnJfi = mJfi ? (FnJfi)(*(void**)mJfi) : nullptr;
        FnOdj fnOdj = mOdj ? (FnOdj)(*(void**)mOdj) : nullptr;
        if (fnJfi && fnOdj) {
            int rs[8] = { 1, 5, 10, 15, 20, 25, 26, 30 };
            for (int r : rs) {
                float hp = fnJfi(r, mJfi);
                int cnt1 = fnOdj(r, 1, mOdj);
                int cnt2 = fnOdj(r, 2, mOdj);
                L("[FORMULA] R%2d: hp=%.1f cnt(1p)=%d cnt(2p)=%d", r, hp, cnt1, cnt2);
            }
        }

        // 2. Test bz.lrc(key, mul) speed multiplier on live bz
        if (mFind && cBz && mBzLrc) {
            Il2CppObject* t = g_api.type_get_object(g_api.class_get_type(cBz));
            void* av[1] = { t }; Il2CppObject* e = nullptr;
            Il2CppObject* arr = g_api.runtime_invoke(mFind, nullptr, av, &e);
            if (!e && arr && g_api.array_length(arr) > 0) {
                void* bz = *(void**)((char*)arr + 0x20);
                if (bz && !IsBadReadPtr(bz, 0xF0)) {
                    float origMul = *(float*)((char*)bz + 0xE0);
                    Il2CppString* key = g_api.string_new("mortuus_mod_spd");
                    float m3 = 3.0f, m1 = 1.0f;
                    void* a1[2] = { key, &m3 };
                    e = nullptr; g_api.runtime_invoke(mBzLrc, (Il2CppObject*)bz, a1, &e);
                    float after3 = *(float*)((char*)bz + 0xE0);
                    void* a2[2] = { key, &m1 };
                    Il2CppObject* e2 = nullptr; g_api.runtime_invoke(mBzLrc, (Il2CppObject*)bz, a2, &e2);
                    float after1 = *(float*)((char*)bz + 0xE0);
                    L("[BZ_SPEED] orig=%.3f -> x3=%.3f(exc=%p) -> x1=%.3f(exc=%p)", origMul, after3, (void*)e, after1, (void*)e2);
                }
            }
        }

        // 3. Inspect NetPlayer RPCs & bcy local avatar creation
        Il2CppClass* cBcy = FC("", "bcy");
        Il2CppClass* cBdn = FC("", "bdn");
        const MethodInfo* mBdnMza = cBdn ? FM(cBdn, "mza", 0) : nullptr;
        L("[NET] cBcy=%p cBdn=%p bdn.mza=%p", (void*)cBcy, (void*)cBdn, (void*)mBdnMza);
    }
bye:
    if (g_log) { fclose(g_log); g_log = nullptr; }
    Sleep(100);
    FreeLibraryAndExitThread(g_self, 0);
}

BOOL APIENTRY DllMain(HMODULE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
