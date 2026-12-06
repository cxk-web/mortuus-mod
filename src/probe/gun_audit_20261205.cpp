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
    ok &= BIND(array_length); ok &= BIND(string_chars);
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
    g_log = fopen("C:\\Users\\cxk\\Desktop\\mortuus\\out\\gun_audit_20261205.log", "w");
    if (!Il2CppBind()) goto bye;
    g_api.thread_attach(g_api.domain_get());
    {
        Il2CppClass* cXl = FC("", "xl");
        Il2CppClass* cZk = FC("", "zk");
        Il2CppClass* cYt = FC("", "yt");
        Il2CppClass* cMs = FC("Brutalist.Modding", "ModdedSync");
        Il2CppClass* cBht = FC("", "bht");
        L("classes xl=%p zk=%p yt=%p ms=%p bht=%p", (void*)cXl, (void*)cZk, (void*)cYt, (void*)cMs, (void*)cBht);

        const MethodInfo* mJix = cXl ? FM(cXl, "jix", 0) : nullptr;
        Il2CppObject* e = nullptr;
        void* fh = mJix ? (void*)g_api.runtime_invoke(mJix, nullptr, nullptr, &e) : nullptr;
        void* dictBllx = nullptr;
        const MethodInfo* mContainsKey = nullptr;
        if (cZk) {
            FieldInfo* fb = FF(cZk, "bllx");
            if (fb) g_api.field_static_get_value(fb, &dictBllx);
            if (dictBllx) {
                Il2CppClass* dk = g_api.object_get_class((Il2CppObject*)dictBllx);
                mContainsKey = FM(dk, "ContainsKey", 1);
            }
        }
        L("fh=%p bllx=%p containsKey=%p", fh, dictBllx, (void*)mContainsKey);

        if (fh && !IsBadReadPtr(fh, 0x60)) {
            void* lst = *(void**)((char*)fh + 0x38);
            if (lst && !IsBadReadPtr(lst, 0x20)) {
                void* items = *(void**)((char*)lst + 0x10);
                int sz = *(int*)((char*)lst + 0x18);
                L("=== xl.guns count=%d ===", sz);
                for (int i = 0; i < sz && items; ++i) {
                    void* xx = *(void**)((char*)items + 0x20 + i * 8);
                    if (!xx || IsBadReadPtr(xx, 0x50)) continue;
                    std::string dn = RdStr(*(void**)((char*)xx + 0x20));
                    int cls = *(int*)((char*)xx + 0x28);
                    std::string fam = RdStr(*(void**)((char*)xx + 0x30));
                    int isMod = 0;
                    if (dictBllx && mContainsKey) {
                        void* av[1] = { xx }; Il2CppObject* e2 = nullptr;
                        Il2CppObject* r = g_api.runtime_invoke(mContainsKey, (Il2CppObject*)dictBllx, av, &e2);
                        if (!e2 && r) isMod = *(unsigned char*)((char*)r + 0x10);
                    }
                    L("  [%2d] mod=%d cls=%d name='%s' fam='%s'", i, isMod, cls, dn.c_str(), fam.c_str());
                }
            }
        }

        if (cYt) {
            const MethodInfo* mAll = FM(cYt, "All", 0);
            e = nullptr;
            Il2CppObject* lst = mAll ? g_api.runtime_invoke(mAll, nullptr, nullptr, &e) : nullptr;
            if (!e && lst && !IsBadReadPtr(lst, 0x20)) {
                void* items = *(void**)((char*)lst + 0x10);
                int sz = *(int*)((char*)lst + 0x18);
                L("=== yt.All() count=%d ===", sz);
                for (int i = 0; i < sz && items; ++i) {
                    void* cg = *(void**)((char*)items + 0x20 + i * 8);
                    if (!cg || IsBadReadPtr(cg, 0xF0)) continue;
                    std::string id = RdStr(*(void**)((char*)cg + 0x18));
                    std::string nm = RdStr(*(void**)((char*)cg + 0x20));
                    int cls = *(int*)((char*)cg + 0xD0);
                    int rpm = *(int*)((char*)cg + 0xD8);
                    int mag = *(int*)((char*)cg + 0xDC);
                    float dmg = *(float*)((char*)cg + 0xE4);
                    L("  yt[%d] id='%s' name='%s' cls=%d rpm=%d mag=%d dmg=%.1f", i, id.c_str(), nm.c_str(), cls, rpm, mag, dmg);
                }
            } else {
                L("yt.All() lst=%p exc=%p", (void*)lst, (void*)e);
            }
        }

        if (cMs) {
            FieldInfo* f = FF(cMs, "bfha");
            void* lst = nullptr; if (f) g_api.field_static_get_value(f, &lst);
            int sz = (lst && !IsBadReadPtr(lst, 0x20)) ? *(int*)((char*)lst + 0x18) : -1;
            L("ModdedSync.bfha=%p count=%d", lst, sz);
        }
        if (cBht) {
            FieldInfo* f = FF(cBht, "boue");
            void* d = nullptr; if (f) g_api.field_static_get_value(f, &d);
            L("bht.boue=%p", d);
        }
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
