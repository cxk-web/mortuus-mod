#include "il2cpp_api.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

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
    ok &= BIND(image_get_name); ok &= BIND(class_from_name); ok &= BIND(class_get_parent);
    ok &= BIND(class_get_field_from_name); ok &= BIND(class_get_method_from_name);
    ok &= BIND(field_static_get_value); ok &= BIND(runtime_invoke); ok &= BIND(thread_attach);
    ok &= BIND(array_length); ok &= BIND(string_chars); ok &= BIND(class_get_type); ok &= BIND(type_get_object);
    return ok;
}

static void L(const char* fmt, ...) {
    char b[1024]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
    if (g_log) { fprintf(g_log, "%s\n", b); fflush(g_log); }
}

static Il2CppClass* FC(const char* ns, const char* nm) {
    size_t n = 0; const Il2CppAssembly** a = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        if (Il2CppClass* k = g_api.class_from_name(g_api.assembly_get_image(a[i]), ns, nm)) return k;
    }
    return nullptr;
}
static const MethodInfo* FM(Il2CppClass* k, const char* nm, int argc) {
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c))
        if (const MethodInfo* m = g_api.class_get_method_from_name(c, nm, argc)) return m;
    return nullptr;
}
static void RdStr(void* s, char* out, int cap) {
    out[0] = 0;
    if (!s || IsBadReadPtr(s, 0x18)) return;
    uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return;
    int k = 0; while (c[k] && k < cap - 1) { out[k] = (char)(c[k] < 128 ? c[k] : '?'); ++k; }
    out[k] = 0;
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = fopen("c:\\Users\\cxk\\Desktop\\mortuus\\out\\verify_20261205.log", "w");
    if (!Il2CppBind()) { L("bind fail"); FreeLibraryAndExitThread(g_self, 1); return 1; }
    g_api.thread_attach(g_api.domain_get());

    // 1. Card pool bve.bxrr
    if (Il2CppClass* cBve = FC("", "bve")) {
        FieldInfo* f = g_api.class_get_field_from_name(cBve, "bxrr");
        void* lst = nullptr; if (f) g_api.field_static_get_value(f, &lst);
        if (lst && !IsBadReadPtr(lst, 0x20)) {
            void* items = *(void**)((char*)lst + 0x10);
            int sz = *(int*)((char*)lst + 0x18);
            L("[PASS] card pool bve.bxrr count=%d", sz);
            for (int i = 0; i < 3 && i < sz; ++i) {
                void* card = *(void**)((char*)items + 0x20 + i * 8);
                char id[64], title[64];
                RdStr(*(void**)((char*)card + 0x10), id, 64);
                RdStr(*(void**)((char*)card + 0x18), title, 64);
                L("  card[%d] id='%s' title='%s'", i, id, title);
            }
        } else L("[FAIL] card pool bve.bxrr null");
    }

    // 2. Gun inventory xl.jix() / <bjxs>k__BackingField
    if (Il2CppClass* cXl = FC("", "xl")) {
        const MethodInfo* mJix = FM(cXl, "jix", 0);
        Il2CppObject* exc = nullptr;
        void* fh = mJix ? (void*)g_api.runtime_invoke(mJix, nullptr, nullptr, &exc) : nullptr;
        if (!fh) {
            FieldInfo* fb = g_api.class_get_field_from_name(cXl, "<bjxs>k__BackingField");
            if (fb) g_api.field_static_get_value(fb, &fh);
        }
        if (fh && !IsBadReadPtr(fh, 0x40)) {
            void* lst = *(void**)((char*)fh + 0x38);
            void* items = lst ? *(void**)((char*)lst + 0x10) : nullptr;
            int sz = lst ? *(int*)((char*)lst + 0x18) : 0;
            L("[PASS] gun pool xl=%p count=%d", fh, sz);
            for (int i = 0; i < 3 && i < sz; ++i) {
                void* g = *(void**)((char*)items + 0x20 + i * 8);
                char nm[64], fam[64];
                RdStr(*(void**)((char*)g + 0x20), nm, 64);
                RdStr(*(void**)((char*)g + 0x30), fam, 64);
                L("  gun[%d] name='%s' family='%s' cls=%d", i, nm, fam, *(int*)((char*)g + 0x28));
            }
            // Check live gun cjy at xl+0x20
            void* w = *(void**)((char*)fh + 0x20);
            if (w && !IsBadReadPtr(w, 0x180)) {
                void* prof = *(void**)((char*)w + 0x20);
                int mag = *(int*)((char*)w + 0x16C);
                int res = *(int*)((char*)w + 0x170);
                int cap = (prof && !IsBadReadPtr(prof, 0x38)) ? *(int*)((char*)prof + 0x30) : -1;
                int rcap = (prof && !IsBadReadPtr(prof, 0x38)) ? *(int*)((char*)prof + 0x34) : -1;
                L("[PASS] live gun cjy=%p mag=%d/%d res=%d/%d dmg=%.2f fire=%.2f",
                  w, mag, cap, res, rcap, *(float*)((char*)w + 0x68), *(float*)((char*)w + 0x80));
            }
        } else L("[INFO] xl instance null (maybe in lobby/menu)");
    }

    // 3. Verify but.umc call-site + cap-site in live memory
    if (Il2CppClass* cBut = FC("", "but")) {
        const MethodInfo* m = FM(cBut, "umc", 1);
        unsigned char* fn = m ? *(unsigned char**)m : nullptr;
        bool okCall = fn && fn[0x155] == 0xE8 && fn[0x15A] == 0x0F && fn[0x15B] == 0x2F && fn[0x15C] == 0x05 && fn[0x161] == 0x0F && fn[0x162] == 0x83;
        bool okCap = fn && fn[0x149] == 0x83 && (fn[0x14A] == 0x78 || fn[0x14A] == 0x79) && fn[0x14B] == 0x28 && fn[0x14C] == 0x06 && fn[0x14D] == 0x0F && fn[0x14E] == 0x8D;
        L("[%s] but.umc=%p callSite+0x155=%d capSite+0x14D=%d", (okCall && okCap) ? "PASS" : "FAIL", (void*)fn, okCall ? 1 : 0, okCap ? 1 : 0);
    }

    // 4. Verify cjy.baxf -> call cjy.baxg in live memory
    if (Il2CppClass* cCjy = FC("", "cjy")) {
        const MethodInfo* mF = FM(cCjy, "baxf", 0);
        const MethodInfo* mG = FM(cCjy, "baxg", 3);
        unsigned char* fnF = mF ? *(unsigned char**)mF : nullptr;
        void* fnG = mG ? *(void**)mG : nullptr;
        int foundOff = -1;
        if (fnF && fnG) {
            for (int i = 0; i < 0x1480; ++i) {
                if (fnF[i] == 0xE8) {
                    int32_t rel = 0; memcpy(&rel, fnF + i + 1, 4);
                    if ((uintptr_t)(fnF + i + 5) + (intptr_t)rel == (uintptr_t)fnG) { foundOff = i; break; }
                }
            }
        }
        L("[%s] cjy.baxf->baxg foundOff=+0x%X", foundOff >= 0 ? "PASS" : "FAIL", foundOff);
    }

    // 5. Verify bnl.Add -> call bve.usu before 66 0F 6E CF
    if (Il2CppClass* cBnl = FC("", "bnl")) {
        Il2CppClass* cBve = FC("", "bve");
        const MethodInfo* mAdd = FM(cBnl, "Add", 1);
        const MethodInfo* mUsu = cBve ? FM(cBve, "usu", 0) : nullptr;
        unsigned char* fnAdd = mAdd ? *(unsigned char**)mAdd : nullptr;
        void* fnUsu = mUsu ? *(void**)mUsu : nullptr;
        int foundOff = -1;
        if (fnAdd && fnUsu) {
            for (int i = 0x28; i < 0x90; ++i) {
                if (fnAdd[i] == 0xE8 && fnAdd[i+5] == 0x66 && fnAdd[i+6] == 0x0F && fnAdd[i+7] == 0x6E && fnAdd[i+8] == 0xCF) {
                    int32_t rel = 0; memcpy(&rel, fnAdd + i + 1, 4);
                    if ((uintptr_t)(fnAdd + i + 5) + (intptr_t)rel == (uintptr_t)fnUsu) { foundOff = i; break; }
                }
            }
        }
        L("[%s] bnl.Add->bve.usu foundOff=+0x%X", foundOff >= 0 ? "PASS" : "FAIL", foundOff);
    }

    if (g_log) fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE m, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(m); g_self = m; HANDLE h = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); if (h) CloseHandle(h); }
    return TRUE;
}
