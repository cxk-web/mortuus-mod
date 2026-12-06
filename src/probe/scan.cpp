// mortuus_scan.dll — runtime instance scanner for the local Mortuus sandbox fixture.
// Enumerates live objects out of the game's own static lists and prints the real
// field values so obfuscated field names can be mapped to game meaning empirically.
#include "il2cpp_api.h"
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include <initializer_list>
#include <stdarg.h>

Il2CppApi g_api{};

static HMODULE Asm() { return GetModuleHandleA("GameAssembly.dll"); }
template <typename T> static bool BindFn(T& fn, const char* name) {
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
    ok &= BIND(class_get_image);
    ok &= BIND(class_instance_size);
    ok &= BIND(class_value_size);
    ok &= BIND(class_get_fields);
    ok &= BIND(class_get_methods);
    ok &= BIND(class_get_field_from_name);
    ok &= BIND(class_get_method_from_name);
    ok &= BIND(class_is_valuetype);
    ok &= BIND(class_from_name);
    ok &= BIND(object_get_class);
    ok &= BIND(field_get_offset);
    ok &= BIND(field_get_name);
    ok &= BIND(field_get_type);
    ok &= BIND(field_get_flags);
    ok &= BIND(field_is_literal);
    ok &= BIND(method_get_name);
    ok &= BIND(method_get_param_count);
    ok &= BIND(method_get_return_type);
    ok &= BIND(method_is_instance);
    ok &= BIND(type_get_name);
    ok &= BIND(type_get_type);
    ok &= BIND(class_from_il2cpp_type);
    ok &= BIND(thread_attach);
    ok &= BIND(runtime_invoke);
    ok &= BIND(string_new);
    ok &= BIND(string_length);
    ok &= BIND(string_chars);
    ok &= BIND(gc_foreach_heap);
    ok &= BIND(field_static_get_value);
    ok &= BIND(field_static_set_value);
    ok &= BIND(array_length);
    return ok;
}

static FILE* g_log = nullptr;
static void L(const char* fmt, ...) {
    if (!g_log) return;
    va_list a; va_start(a, fmt);
    vfprintf(g_log, fmt, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
}

static std::string FullName(Il2CppClass* k) {
    if (!k) return "<?>";
    const char* ns = g_api.class_get_namespace(k);
    const char* n = g_api.class_get_name(k);
    std::string s;
    if (ns && *ns) { s += ns; s += '.'; }
    s += n ? n : "?";
    return s;
}

static Il2CppImage* ImgByName(const char* name) {
    size_t n = 0;
    const Il2CppAssembly** as = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(as[i]);
        const char* in = g_api.image_get_name(img);
        if (in && strcmp(in, name) == 0) return img;
    }
    return nullptr;
}

static Il2CppClass* FindClass(const char* cls) {
    std::string s(cls);
    std::string ns, name;
    size_t dot = s.rfind('.');
    if (dot == std::string::npos) { ns = ""; name = s; }
    else { ns = s.substr(0, dot); name = s.substr(dot + 1); }
    size_t n = 0;
    const Il2CppAssembly** as = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(as[i]);
        Il2CppClass* k = g_api.class_from_name(img, ns.c_str(), name.c_str());
        if (k) return k;
    }
    return nullptr;
}

// ---- generic value printing -------------------------------------------------
static bool TypeIsValue(Il2CppClass* k) { return k && g_api.class_is_valuetype(k); }

static void PrintFieldValue(const char* label, const Il2CppType* t, void* addr) {
    const char* tn = g_api.type_get_name(t);
    if (!tn) tn = "?";
    if (!strcmp(tn, "System.Single")) { float v; memcpy(&v, addr, 4); L("    %-34s f  %10.3f", label, v); return; }
    if (!strcmp(tn, "System.Int32")) { int32_t v; memcpy(&v, addr, 4); L("    %-34s i  %10d", label, v); return; }
    if (!strcmp(tn, "System.UInt32")) { uint32_t v; memcpy(&v, addr, 4); L("    %-34s u  %10u", label, v); return; }
    if (!strcmp(tn, "System.UInt16")) { uint16_t v; memcpy(&v, addr, 2); L("    %-34s u16 %9u", label, v); return; }
    if (!strcmp(tn, "System.Byte")) { uint8_t v; memcpy(&v, addr, 1); L("    %-34s b  %10u", label, v); return; }
    if (!strcmp(tn, "System.SByte")) { int8_t v; memcpy(&v, addr, 1); L("    %-34s sb %10d", label, v); return; }
    if (!strcmp(tn, "System.Boolean")) { uint8_t v; memcpy(&v, addr, 1); L("    %-34s z  %10d", label, v ? 1 : 0); return; }
    if (!strcmp(tn, "System.Int64") || !strcmp(tn, "System.UInt64") || !strcmp(tn, "System.Double")) {
        uint64_t v; memcpy(&v, addr, 8); L("    %-34s q  0x%016llX", label, (unsigned long long)v); return;
    }
    if (!strcmp(tn, "UnityEngine.Vector3")) {
        float x, y, z; memcpy(&x, addr, 4); memcpy(&y, (char*)addr + 4, 4); memcpy(&z, (char*)addr + 8, 4);
        L("    %-34s v3 (%.2f, %.2f, %.2f)", label, x, y, z); return;
    }
    if (!strcmp(tn, "UnityEngine.Vector2")) {
        float x, y; memcpy(&x, addr, 4); memcpy(&y, (char*)addr + 4, 4);
        L("    %-34s v2 (%.2f, %.2f)", label, x, y); return;
    }
    if (!strcmp(tn, "UnityEngine.Quaternion")) {
        float x, y, z, w; memcpy(&x, addr, 4); memcpy(&y, (char*)addr + 4, 4); memcpy(&z, (char*)addr + 8, 4); memcpy(&w, (char*)addr + 12, 4);
        L("    %-34s q4 (%.3f, %.3f, %.3f, %.3f)", label, x, y, z, w); return;
    }
    // reference type -> pointer
    void* p; memcpy(&p, addr, 8);
    if (!p) { L("    %-34s %s = null", label, tn); return; }
    Il2CppClass* k = nullptr;
    Il2CppClass* kk = g_api.class_from_il2cpp_type(t);
    if (kk && g_api.class_is_valuetype(kk)) { L("    %-34s %s (struct, %p)", label, tn, p); return; }
    if (IsBadReadPtr(p, 16)) { L("    %-34s %s @%p (bad ptr)", label, tn, p); return; }
    k = g_api.object_get_class((Il2CppObject*)p);
    if (k) {
        std::string cn = FullName(k);
        if (!strcmp(g_api.class_get_name(k), "String")) {
            Il2CppString* s = (Il2CppString*)p;
            int32_t len = g_api.string_length ? g_api.string_length(s) : 0;
            char buf[128] = {0};
            if (len > 0 && g_api.string_chars) {
                uint16_t* ch = g_api.string_chars(s);
                int c = len < 60 ? len : 60;
                for (int i = 0; i < c; ++i) buf[i] = (char)(ch[i] < 128 ? ch[i] : '?');
            }
            L("    %-34s str \"%s\"", label, buf);
        } else {
            L("    %-34s obj %s @%p", label, cn.c_str(), p);
        }
    } else {
        L("    %-34s %s @%p (?)", label, tn, p);
    }
}

static void DumpInstance(Il2CppObject* o, const char* tag) {
    if (!o) { L("  [%s] null", tag); return; }
    Il2CppClass* k = g_api.object_get_class(o);
    L("  [%s] @%p class=%s", tag, (void*)o, FullName(k).c_str());
    for (Il2CppClass* c = k; c; c = g_api.class_get_parent(c)) {
        void* it = nullptr;
        FieldInfo* f = nullptr;
        while ((f = g_api.class_get_fields(c, &it)) != nullptr) {
            int32_t fl = g_api.field_get_flags(f);
            if (fl & 0x10) continue;           // static
            if (g_api.field_is_literal(f)) continue;
            size_t off = g_api.field_get_offset(f);
            if (off > 0x4000) continue;
            const char* fn = g_api.field_get_name(f);
            char label[128];
            snprintf(label, sizeof(label), "+0x%03zX %s", off, fn);
            PrintFieldValue(label, g_api.field_get_type(f), (char*)o + off);
        }
        if (c == g_api.class_get_parent(c)) break;
    }
}

static void CallSingleGetter(Il2CppObject* o, const char* mname) {
    Il2CppClass* k = g_api.object_get_class(o);
    const MethodInfo* m = g_api.class_get_method_from_name(k, mname, 0);
    if (!m) { L("    call %-10s -> no such method", mname); return; }
    Il2CppObject* r = g_api.runtime_invoke(m, o, nullptr, nullptr);
    if (!r) { L("    call %-10s -> null", mname); return; }
    float v; memcpy(&v, (char*)r + 0x10, 4);
    L("    call %-10s -> %.4f", mname, v);
}

static void CallV3Getter(Il2CppObject* o, const char* mname) {
    Il2CppClass* k = g_api.object_get_class(o);
    const MethodInfo* m = g_api.class_get_method_from_name(k, mname, 0);
    if (!m) { L("    call %-10s -> no such method", mname); return; }
    Il2CppObject* r = g_api.runtime_invoke(m, o, nullptr, nullptr);
    if (!r) { L("    call %-10s -> null", mname); return; }
    float x, y, z; memcpy(&x, (char*)r + 0x10, 4); memcpy(&y, (char*)r + 0x14, 4); memcpy(&z, (char*)r + 0x18, 4);
    L("    call %-10s -> (%.2f, %.2f, %.2f)", mname, x, y, z);
}

// Read a static List<T> field of a class and return its elements.
static int ReadStaticList(Il2CppClass* k, const char* fieldName, std::vector<Il2CppObject*>& out) {
    out.clear();
    FieldInfo* f = g_api.class_get_field_from_name(k, fieldName);
    if (!f) return -1;
    Il2CppObject* list = nullptr;
    g_api.field_static_get_value(f, &list);
    if (!list) return -2;
    Il2CppClass* lk = g_api.object_get_class(list);
    FieldInfo* itemsF = g_api.class_get_field_from_name(lk, "_items");
    FieldInfo* sizeF = g_api.class_get_field_from_name(lk, "_size");
    if (!itemsF || !sizeF) return -3;
    Il2CppObject* items = nullptr;
    int32_t size = 0;
    memcpy(&items, (char*)list + g_api.field_get_offset(itemsF), 8);
    memcpy(&size, (char*)list + g_api.field_get_offset(sizeF), 4);
    if (!items || size <= 0) return 0;
    int32_t cap = g_api.array_length ? g_api.array_length(items) : size;
    if (size > cap) size = cap;
    if (size > 200) size = 200;
    for (int32_t i = 0; i < size; ++i) {
        Il2CppObject* e = nullptr;
        memcpy(&e, (char*)items + 0x20 + (size_t)i * 8, 8);
        if (e) out.push_back(e);
    }
    return (int)out.size();
}

static DWORD WINAPI Worker(LPVOID self) {
    (void)self;
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "D:\\deepseek\\other\\mortuus_mod\\out\\scan_%lu.log", (unsigned long)GetCurrentProcessId());
    g_log = fopen(path, "w");
    if (!g_log) return 0;
    L("# mortuus runtime scan  pid=%lu", (unsigned long)GetCurrentProcessId());
    if (!Il2CppBind()) { L("bind failed"); fclose(g_log); return 0; }
    g_api.thread_attach(g_api.domain_get());

    // 1. enemy base class list
    struct Tgt { const char* cls; const char* field; };
    Tgt targets[] = {
        { "bvz", "All" },
        { "boj", "Living" },
        { "bni", "Juggernauts" },
        { "Brutalist.Net.NetPlayer", "All" },
    };
    for (auto& t : targets) {
        Il2CppClass* k = FindClass(t.cls);
        if (!k) { L("\n### %s : class not found", t.cls); continue; }
        std::vector<Il2CppObject*> objs;
        int r = ReadStaticList(k, t.field, objs);
        L("\n### %s.%s -> %d (rc=%d)  classsize=0x%X", t.cls, t.field, (int)objs.size(), r, g_api.class_instance_size(k));
        for (size_t i = 0; i < objs.size() && i < 6; ++i) {
            DumpInstance(objs[i], t.cls);
            if (!strcmp(t.cls, "bvz")) {
                CallSingleGetter(objs[i], "vmz");
                CallSingleGetter(objs[i], "vne");
                CallSingleGetter(objs[i], "voh");
                CallSingleGetter(objs[i], "vnp");
                CallSingleGetter(objs[i], "vnb");
                CallV3Getter(objs[i], "vnq");
                CallV3Getter(objs[i], "vom");
            }
        }
    }

    // 2. player-ish classes of interest, first instance via heap scan
    const char* probeClasses[] = { "blq", "bvz", "boj", "bni" };
    (void)probeClasses;

    L("\n# done");
    fclose(g_log);
    g_log = nullptr;
    FreeLibraryAndExitThread((HMODULE)self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        HANDLE t = CreateThread(nullptr, 0, Worker, h, 0, nullptr);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
