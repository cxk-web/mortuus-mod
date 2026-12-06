// bindchk: report which il2cpp exports exist (GetProcAddress truth, no PE parsing).
#include "il2cpp_api.h"
#include <stdio.h>

static HMODULE g_self = nullptr;
static void L(FILE* f, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap); fputc('\n', f); fflush(f);
}
static DWORD WINAPI Worker(LPVOID) {
    FILE* f = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\bindchk.log", "w");
    if (!f) return 1;
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    L(f, "GameAssembly=%p", (void*)ga);
    const char* names[] = {
        "il2cpp_class_get_type", "il2cpp_type_get_object", "il2cpp_class_get_type_token",
        "il2cpp_object_unbox", "il2cpp_gc_foreach_heap", "il2cpp_class_get_interfaces",
        "il2cpp_class_get_property_from_name", "il2cpp_field_get_value",
        "il2cpp_field_set_value", "il2cpp_field_static_get_value", "il2cpp_field_static_set_value",
        "il2cpp_method_get_param_name", "il2cpp_class_get_nested_types",
        "il2cpp_image_get_class_count", "il2cpp_domain_get_assemblies",
        "il2cpp_gc_disable", "il2cpp_gc_enable", "il2cpp_gchandle_foreach_get_target",
        "il2cpp_class_get_element_class", "il2cpp_array_element_size",
        "il2cpp_class_get_type_rank", "il2cpp_class_get_rank", "il2cpp_class_is_generic",
        "il2cpp_class_get_declaring_type", "il2cpp_type_get_object",
        "il2cpp_runtime_invoke", "il2cpp_class_get_methods", "il2cpp_object_get_class",
        "il2cpp_class_get_name", "il2cpp_class_get_namespace"
    };
    int total = 0, have = 0;
    for (const char* n : names) {
        total++;
        void* p = (void*)GetProcAddress(ga, n);
        if (p) have++;
        L(f, "%s %s %p", p ? "HAVE" : "----", n, p);
    }
    L(f, "summary %d/%d", have, total);
    fclose(f);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}
BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr); }
    return TRUE;
}
