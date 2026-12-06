// mortuus_probe.dll — IL2CPP metadata dumper (authorized local fixture).
// Injected into the game process; enumerates assemblies/classes/fields/methods and
// writes a plain-text report so every later offset comes from measured data.
#include "il2cpp_api.h"
#include <stdio.h>
#include <string>
#include <vector>
#include <algorithm>

Il2CppApi g_api{};

static HMODULE Asm() { return GetModuleHandleA("GameAssembly.dll"); }

static char g_missBuf[2048];
template <typename T>
static bool BindFn(T& fn, const char* name) {
    fn = reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(Asm(), name)));
    if (!fn) {
        size_t len = strlen(g_missBuf);
        snprintf(g_missBuf + len, sizeof(g_missBuf) - len, "%s,", name);
    }
    return fn != nullptr;
}

#define BIND(n) BindFn(g_api.n, "il2cpp_" #n)

bool Il2CppBind() {
    if (!Asm()) return false;
    bool ok = true;
    ok &= BIND(domain_get);
    ok &= BIND(domain_get_assemblies);
    ok &= BIND(domain_assembly_open);
    ok &= BIND(assembly_get_image);
    ok &= BIND(image_get_name);
    ok &= BIND(image_get_class_count);
    ok &= BIND(image_get_class);
    ok &= BIND(class_get_name);
    ok &= BIND(class_get_namespace);
    ok &= BIND(class_get_parent);
    ok &= BIND(class_get_image);
    ok &= BIND(class_get_flags);
    ok &= BIND(class_instance_size);
    ok &= BIND(class_value_size);
    ok &= BIND(class_get_type_token);
    ok &= BIND(class_get_static_field_data);
    ok &= BIND(class_get_fields);
    ok &= BIND(class_get_methods);
    ok &= BIND(class_get_field_from_name);
    ok &= BIND(class_get_method_from_name);
    ok &= BIND(class_is_valuetype);
    ok &= BIND(class_is_enum);
    ok &= BIND(class_is_interface);
    ok &= BIND(class_is_abstract);
    ok &= BIND(class_is_generic);
    ok &= BIND(class_from_name);
    ok &= BIND(object_get_class);
    ok &= BIND(field_get_offset);
    ok &= BIND(field_get_name);
    ok &= BIND(field_get_type);
    ok &= BIND(field_get_flags);
    ok &= BIND(field_is_literal);
    ok &= BIND(method_get_name);
    ok &= BIND(method_get_param_count);
    ok &= BIND(method_get_param_name);
    ok &= BIND(method_get_param);
    ok &= BIND(method_get_return_type);
    ok &= BIND(method_get_token);
    ok &= BIND(method_get_flags);
    ok &= BIND(method_is_instance);
    ok &= BIND(method_is_generic);
    ok &= BIND(type_get_name);
    ok &= BIND(type_get_type);
    ok &= BIND(class_from_il2cpp_type);
    ok &= BIND(thread_attach);
    ok &= BIND(object_new);
    ok &= BIND(runtime_class_init);
    ok &= BIND(runtime_invoke);
    ok &= BIND(string_new);
    ok &= BIND(string_length);
    ok &= BIND(string_chars);
    ok &= BIND(gc_foreach_heap);
    return ok;
}

static bool g_done = false;
static HMODULE g_self = nullptr;
static char g_status[512] = "init";

static void Log(const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    OutputDebugStringA(buf);
    OutputDebugStringA("\n");
    if (FILE* f = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\probe_live.log", "a")) {
        fprintf(f, "%s\n", buf);
        fclose(f);
    }
}

static FILE* g_out = nullptr;

static bool IsSkippedImage(const char* name) {
    static const char* skip[] = {"UnityEngine.", "Unity.", "System", "mscorlib", "Mono.", "netstandard",
                                 "Microsoft.", "Newtonsoft", "DOTween", "Facepunch", "Mirror",
                                 "kcp2k", "Telepathy", "SimpleWeb", "Dissonance", "AstarPathfinding",
                                 "Clipper2Lib", "Pathfinding.", "GUPS.", "Game.Art",
                                 "andywiecko", "PackageTools", "Assembly-CSharp-firstpass"};
    for (const char* s : skip) {
        if (strncmp(name, s, strlen(s)) == 0) return true;
    }
    return false;
}

static void DumpType(std::string& s, const Il2CppType* t) {
    const char* n = g_api.type_get_name(t);
    s += n ? n : "?";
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
        std::string ty;
        DumpType(ty, g_api.field_get_type(f));
        fprintf(g_out, "F\t%lld\t%s\t%s\t0x%X%s\n", (long long)off, fn ? fn : "?",
                ty.c_str(), flags, isStatic ? "\tstatic" : "");
    }

    iter = nullptr;
    uintptr_t gabase = (uintptr_t)Asm();
    while (const MethodInfo* m = g_api.class_get_methods(k, &iter)) {
        const char* mn = g_api.method_get_name(m);
        int pc = g_api.method_get_param_count(m);
        uintptr_t ptr = *(uintptr_t*)m;  // MethodInfo.methodPointer is the first field
        std::string params;
        for (int i = 0; i < pc; ++i) {
            const char* pn = g_api.method_get_param_name(m, i);
            if (i) params += ",";
            params += pn ? pn : "?";
        }
        std::string ret;
        DumpType(ret, g_api.method_get_return_type(m));
        uint32_t flags = 0;
        g_api.method_get_flags(m, &flags);
        fprintf(g_out, "M\t0x%llX\t%s\t%d\t%s\t%s\t0x%X\t%s\n",
                (unsigned long long)(ptr >= gabase ? ptr - gabase : 0), mn ? mn : "?", pc,
                params.c_str(), ret.c_str(), flags,
                g_api.method_is_instance(m) ? "inst" : "static");
    }
}

static void EnumerateImages(const char* onlyImageFilter) {
    Il2CppDomain* dom = g_api.domain_get();
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(dom, &n);
    snprintf(g_status, sizeof(g_status), "assemblies=%zu", n);
    Log("[probe] domain=%p assemblies=%zu", dom, n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(asms[i]);
        const char* iname = g_api.image_get_name(img);
        if (!iname) continue;
        if (!(onlyImageFilter && *onlyImageFilter) && IsSkippedImage(iname)) continue;
        if (onlyImageFilter && *onlyImageFilter && strstr(iname, onlyImageFilter) == nullptr) continue;
        size_t cc = g_api.image_get_class_count(img);
        fprintf(g_out, "#IMAGE\t%s\tclasses=%zu\n", iname, cc);
        for (size_t c = 0; c < cc; ++c) {
            Il2CppClass* k = g_api.image_get_class(img, c);
            if (!k) continue;
            DumpClass(k, iname);
        }
        Log("[probe] image %s classes=%zu dumped", iname, cc);
    }
}

static DWORD WINAPI Worker(LPVOID) {
    AllocConsole();
    FILE* con = nullptr;
    freopen_s(&con, "CONOUT$", "w", stdout);
    CreateDirectoryA("D:\\deepseek\\other\\mortuus_mod\\out", nullptr);

    if (!Il2CppBind()) {
        Log("[probe] bind failed hr=%lu missing=[%s]", GetLastError(), g_missBuf);
        g_done = true;
        return 1;
    }
    Log("[probe] il2cpp API bound, GameAssembly=%p", Asm());
    Il2CppDomain* dom = g_api.domain_get();
    if (!dom) { Log("[probe] domain null"); g_done = true; return 1; }
    void* th = g_api.thread_attach(dom);
    Log("[probe] domain=%p thread=%p", dom, th);

    char filter[128] = {0};
    GetEnvironmentVariableA("MORTUUS_DUMP_FILTER", filter, sizeof(filter));
#ifdef OUT_PATH_OVERRIDE
    const char* outPath = OUT_PATH_OVERRIDE;
#else
    const char* outPath = "D:\\deepseek\\other\\mortuus_mod\\out\\dump.txt";
#endif
    if (fopen_s(&g_out, outPath, "wb") != 0 || !g_out) {
        Log("[probe] cannot open %s", outPath);
        g_done = true;
        return 1;
    }
    fprintf(g_out, "#mortuus_probe dump\n");
#ifdef FORCE_FILTER
    if (!filter[0]) snprintf(filter, sizeof(filter), "%s", FORCE_FILTER);
#endif
    EnumerateImages(filter[0] ? filter : nullptr);
    fflush(g_out);
    fclose(g_out);
    g_out = nullptr;
    Log("[probe] dump complete -> %s", outPath);
    if (FILE* m = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\probe_done.txt", "wb")) {
        fprintf(m, "ok\n");
        fclose(m);
    }
    g_done = true;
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




