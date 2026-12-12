// dump_live.cpp — clean IL2CPP metadata dumper (with method param types)
#include "il2cpp_api.h"
#include <stdio.h>
#include <string>

Il2CppApi g_api{};
static HMODULE g_self = nullptr;
static FILE* g_out = nullptr;

static HMODULE Asm() { return GetModuleHandleA("GameAssembly.dll"); }

template <typename T>
static bool BindFn(T& fn, const char* name) {
    fn = reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(Asm(), name)));
    return fn != nullptr;
}
#define BIND(n) BindFn(g_api.n, "il2cpp_" #n)

bool Il2CppBind() {
    if (!Asm()) return false;
    bool ok = true;
    ok &= BIND(domain_get);
    ok &= BIND(domain_get_assemblies);
    ok &= BIND(assembly_get_image);
    ok &= BIND(image_get_name);
    ok &= BIND(image_get_class_count);
    ok &= BIND(image_get_class);
    ok &= BIND(class_get_name);
    ok &= BIND(class_get_namespace);
    ok &= BIND(class_get_parent);
    ok &= BIND(class_get_flags);
    ok &= BIND(class_instance_size);
    ok &= BIND(class_get_type_token);
    ok &= BIND(class_get_fields);
    ok &= BIND(class_get_methods);
    ok &= BIND(field_get_offset);
    ok &= BIND(field_get_name);
    ok &= BIND(field_get_type);
    ok &= BIND(field_get_flags);
    ok &= BIND(method_get_name);
    ok &= BIND(method_get_param_count);
    ok &= BIND(method_get_param_name);
    ok &= BIND(method_get_param);
    ok &= BIND(method_get_return_type);
    ok &= BIND(method_get_flags);
    ok &= BIND(method_is_instance);
    ok &= BIND(type_get_name);
    ok &= BIND(thread_attach);
    return ok;
}

static void Log(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (FILE* f = fopen("C:\\Users\\cxk\\Desktop\\fanzhongli\\mortuus\\out\\dump_live_20261210.log", "a")) {
        fprintf(f, "%s\n", buf);
        fclose(f);
    }
}

static bool IsSkippedImage(const char* name) {
    static const char* skip[] = {
        "UnityEngine.", "Unity.", "System", "mscorlib", "Mono.", "netstandard",
        "Microsoft.", "Newtonsoft", "DOTween", "Facepunch", "Mirror",
        "kcp2k", "Telepathy", "SimpleWeb", "Dissonance", "AstarPathfinding",
        "Clipper2Lib", "Pathfinding.", "GUPS.", "Game.Art",
        "andywiecko", "PackageTools", "Assembly-CSharp-firstpass"
    };
    for (const char* s : skip) {
        if (strncmp(name, s, strlen(s)) == 0) return true;
    }
    return false;
}

static void DumpClass(Il2CppClass* k, const char* image) {
    const char* ns = g_api.class_get_namespace(k);
    const char* nm = g_api.class_get_name(k);
    Il2CppClass* parent = g_api.class_get_parent(k);
    int32_t size = g_api.class_instance_size(k);
    fprintf(g_out, "C\t%s\t%s%s%s\t%s\t%d\t0x%X\t0x%08X\n", image,
            ns && *ns ? ns : "", ns && *ns ? "." : "", nm ? nm : "?",
            parent && g_api.class_get_name(parent) ? g_api.class_get_name(parent) : "-",
            size, g_api.class_get_type_token(k), g_api.class_get_flags(k));

    void* iter = nullptr;
    while (FieldInfo* f = g_api.class_get_fields(k, &iter)) {
        const char* fn = g_api.field_get_name(f);
        size_t off = g_api.field_get_offset(f);
        int32_t flags = g_api.field_get_flags(f);
        bool isStatic = (flags & 0x10) != 0;
        const Il2CppType* ft = g_api.field_get_type(f);
        const char* ty = ft ? g_api.type_get_name(ft) : "?";
        fprintf(g_out, "F\t%lld\t%s\t%s\t0x%X%s\n", (long long)off, fn ? fn : "?",
                ty ? ty : "?", flags, isStatic ? "\tstatic" : "");
    }

    iter = nullptr;
    uintptr_t gabase = (uintptr_t)Asm();
    while (const MethodInfo* m = g_api.class_get_methods(k, &iter)) {
        const char* mn = g_api.method_get_name(m);
        int pc = g_api.method_get_param_count(m);
        uintptr_t ptr = *(uintptr_t*)m;
        std::string params;
        for (int i = 0; i < pc; ++i) {
            const Il2CppType* pt = g_api.method_get_param(m, i);
            const char* ptn = pt ? g_api.type_get_name(pt) : "?";
            const char* pn = g_api.method_get_param_name(m, i);
            if (i) params += ",";
            params += (ptn ? ptn : "?");
            params += " ";
            params += (pn ? pn : "?");
        }
        const Il2CppType* rt = g_api.method_get_return_type(m);
        const char* ret = rt ? g_api.type_get_name(rt) : "?";
        uint32_t flags = 0;
        g_api.method_get_flags(m, &flags);
        fprintf(g_out, "M\t0x%llX\t%s\t%d\t%s\t%s\t0x%X\t%s\n",
                (unsigned long long)(ptr >= gabase ? ptr - gabase : 0), mn ? mn : "?", pc,
                params.c_str(), ret ? ret : "?", flags,
                g_api.method_is_instance(m) ? "inst" : "static");
    }
}

static DWORD WINAPI Worker(LPVOID) {
    CreateDirectoryA("C:\\Users\\cxk\\Desktop\\fanzhongli\\mortuus\\out", nullptr);
    if (!Il2CppBind()) {
        Log("[dump_live] Il2CppBind failed");
        FreeLibraryAndExitThread(g_self, 1);
        return 1;
    }
    Il2CppDomain* dom = g_api.domain_get();
    if (!dom) {
        Log("[dump_live] domain null");
        FreeLibraryAndExitThread(g_self, 1);
        return 1;
    }
    g_api.thread_attach(dom);
    const char* outPath = "C:\\Users\\cxk\\Desktop\\fanzhongli\\mortuus\\out\\dump_20261210.txt";
    g_out = fopen(outPath, "wb");
    if (!g_out) {
        Log("[dump_live] fopen failed");
        FreeLibraryAndExitThread(g_self, 1);
        return 1;
    }
    fprintf(g_out, "#mortuus_dump_live v2\n");
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(dom, &n);
    Log("[dump_live] GameAssembly=%p assemblies=%zu", Asm(), n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(asms[i]);
        const char* iname = g_api.image_get_name(img);
        if (!iname) continue;
        if (IsSkippedImage(iname)) continue;
        size_t cc = g_api.image_get_class_count(img);
        fprintf(g_out, "#IMAGE\t%s\tclasses=%zu\n", iname, cc);
        for (size_t c = 0; c < cc; ++c) {
            Il2CppClass* k = g_api.image_get_class(img, c);
            if (!k) continue;
            DumpClass(k, iname);
        }
        Log("[dump_live] dumped %s (%zu classes)", iname, cc);
    }
    fflush(g_out);
    fclose(g_out);
    g_out = nullptr;
    Log("[dump_live] DONE -> %s", outPath);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(mod);
        g_self = mod;
        HANDLE h = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    }
    return TRUE;
}
