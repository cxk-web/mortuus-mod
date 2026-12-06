#include "il2cpp_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <windows.h>

Il2CppApi g_api{};

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;
static int g_missing = 0;

static void L(const char* fmt, ...) {
    if (!g_log) return;
    va_list a; va_start(a, fmt);
    vfprintf(g_log, fmt, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
}

template <typename T> static bool BindFn(T& fn, const char* name) {
    fn = (T)GetProcAddress(GetModuleHandleA("GameAssembly.dll"), name);
    return fn != nullptr;
}
#define BIND(n) do { if (!BindFn(g_api.n, "il2cpp_" #n)) { L("MISSING il2cpp_" #n); g_missing++; } } while (0)

bool Il2CppBind() {
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image);
    BIND(class_from_name); BIND(class_get_method_from_name); BIND(runtime_invoke);
    BIND(thread_attach); BIND(object_get_class); BIND(class_get_field_from_name);
    BIND(field_get_offset); BIND(field_static_get_value); BIND(array_length);
    BIND(string_chars); BIND(class_get_type); BIND(type_get_object);
    BIND(class_get_name); BIND(class_get_namespace);
    return g_missing == 0;
}

static Il2CppClass* FindClass(const char* ns, const char* name) {
    size_t n = 0;
    const Il2CppAssembly** as = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    for (size_t i = 0; i < n; i++) {
        Il2CppClass* k = g_api.class_from_name(g_api.assembly_get_image(as[i]), ns, name);
        if (k) return k;
    }
    return nullptr;
}

static void* FindAll(Il2CppClass* k, int* outCount) {
    if (outCount) *outCount = 0;
    Il2CppClass* oc = FindClass("UnityEngine", "Object");
    if (!oc || !k) return nullptr;
    const MethodInfo* m = g_api.class_get_method_from_name(oc, "FindObjectsOfTypeAll", 1);
    if (!m) { L("FindObjectsOfTypeAll not found"); return nullptr; }
    Il2CppObject* typeObj = g_api.type_get_object(g_api.class_get_type(k));
    if (!typeObj) { L("type object null"); return nullptr; }
    void* argv[1] = { typeObj };
    Il2CppObject* exc = nullptr;
    Il2CppObject* r = g_api.runtime_invoke(m, nullptr, argv, &exc);
    if (!r) { L("FindAll returned null exc=%p", (void*)exc); return nullptr; }
    int len = g_api.array_length(r);
    if (outCount) *outCount = len;
    if (len <= 0) return nullptr;
    return *(void**)((char*)r + 0x20);
}

static const char* StrOf(void* s) {
    static char buf[128];
    buf[0] = 0;
    if (!s) return buf;
    uint16_t* c = g_api.string_chars((Il2CppString*)s);
    if (!c) return buf;
    int i = 0;
    while (c[i] && i < 120) { buf[i] = (char)(c[i] < 128 ? c[i] : '?'); i++; }
    buf[i] = 0;
    return buf;
}

static DWORD WINAPI Worker(LPVOID) {
    g_log = nullptr;
    char path[MAX_PATH];
    wsprintfA(path, "D:\\deepseek\\other\\mortuus_mod\\out\\perk_%p.log", (void*)g_self);
    g_log = fopen(path, "w");
    if (!g_log) return 0;
    L("bind=%d missing=%d", Il2CppBind() ? 1 : 0, g_missing);
    if (!g_api.domain_get) { L("no api"); return 0; }
    g_api.thread_attach(g_api.domain_get());

    // 1) card pool: bnb static List<bmy> bror
    Il2CppClass* kPool = FindClass("", "bnb");
    L("class bnb=%p", (void*)kPool);
    if (kPool) {
        FieldInfo* f = g_api.class_get_field_from_name(kPool, "bror");
        L("field bror=%p", (void*)f);
        if (f) {
            void* lst = nullptr;
            g_api.field_static_get_value(f, &lst);
            L("bror list=%p", lst);
            if (lst) {
                void* items = *(void**)((char*)lst + 0x10);
                int cnt = items ? g_api.array_length((Il2CppObject*)items) : -1;
                L("bror items=%p count=%d", items, cnt);
                if (items && cnt > 0) {
                    int shown = cnt < 8 ? cnt : 8;
                    for (int i = 0; i < shown; i++) {
                        void* card = *(void**)((char*)items + 0x20 + i * 8);
                        if (!card) { L("  [%d] null", i); continue; }
                        Il2CppClass* ck = g_api.object_get_class((Il2CppObject*)card);
                        const char* name = StrOf(*(void**)((char*)card + 0x10));
                        const char* desc = StrOf(*(void**)((char*)card + 0x18));
                        L("  [%d] card=%p class=%s name='%s' desc='%s'", i, card,
                          ck ? g_api.class_get_name(ck) : "?", name, desc);
                    }
                }
            }
        }
    }

    // 2) roguelike manager instance
    Il2CppClass* kR = FindClass("Brutalist.Dungeon", "DungeonRoguelike");
    L("class DungeonRoguelike=%p", (void*)kR);
    if (kR) {
        int cnt = 0;
        void* first = FindAll(kR, &cnt);
        L("roguelike instances=%d first=%p", cnt, first);
        if (first) {
            int dleft = *(int*)((char*)first + 0x04);
            int cards = *(int*)((char*)first + 0x24);
            int after = *(int*)((char*)first + 0x20);
            void* offers = *(void**)((char*)first + 0x68);
            int ocount = -1;
            if (offers) {
                void* oitems = *(void**)((char*)offers + 0x10);
                ocount = oitems ? g_api.array_length((Il2CppObject*)oitems) : -1;
            }
            L("fields: DraftLeft=%d Cards=%d DraftAfterRounds=%d offers=%p offersCount=%d",
              dleft, cards, after, offers, ocount);
        }
    }
    L("done");
    fclose(g_log);
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
