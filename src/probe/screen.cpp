// screen.cpp — reports Unity Screen size, camera pixel rect and camera pixel size
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include "../probe/il2cpp_api.h"

static Il2CppApi g_api;
static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;

static void L(const char* fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}

typedef void* (*fn_obj)(void*);

int main();

static DWORD WINAPI Worker(LPVOID) {
    g_api.Init();
    g_api.thread_attach(g_api.domain_get());
    L("== screen probe ==");

    Il2CppClass* cScreen = g_api.class_from_name(g_api.assembly_get_image(
        g_api.domain_get_assemblies(g_api.domain_get(), nullptr)[0]), "", "Screen");

    // Screen lives in UnityEngine.CoreModule; walk all assemblies
    size_t n = 0;
    const Il2CppAssembly** asms = g_api.domain_get_assemblies(g_api.domain_get(), &n);
    Il2CppClass* cCam = nullptr;
    for (size_t i = 0; i < n; ++i) {
        Il2CppImage* img = g_api.assembly_get_image(asms[i]);
        if (!img) continue;
        if (!cScreen) cScreen = g_api.class_from_name(img, "UnityEngine", "Screen");
        if (!cCam) cCam = g_api.class_from_name(img, "UnityEngine", "Camera");
    }
    L("Screen class=%p Camera class=%p", (void*)cScreen, (void*)cCam);

    auto callInt = [](Il2CppClass* k, const char* name) -> int {
        if (!k) return -1;
        const MethodInfo* m = g_api.class_get_method_from_name(k, name, 0);
        if (!m) { return -2; }
        Il2CppObject* ret = g_api.runtime_invoke(m, nullptr, nullptr, nullptr);
        return ret ? *(int*)((char*)ret + 0x10) : -3;
    };
    L("Screen.width=%d Screen.height=%d", callInt(cScreen, "get_width"), callInt(cScreen, "get_height"));

    // camera
    Il2CppObject* cam = nullptr;
    const MethodInfo* gm = cCam ? g_api.class_get_method_from_name(cCam, "get_main", 0) : nullptr;
    if (gm) cam = g_api.runtime_invoke(gm, nullptr, nullptr, nullptr);
    if (!cam) {
        const MethodInfo* fAll = g_api.class_get_method_from_name(
            g_api.class_from_name(nullptr, "UnityEngine", "Object"), "FindObjectsOfTypeAll", 1);
        (void)fAll;
        L("camera main null");
    }
    if (cam) {
        int pw = callInt(cCam, "get_pixelWidth");
        int ph = callInt(cCam, "get_pixelHeight");
        // pixelWidth/Height are instance methods -> invoke with cam
        const MethodInfo* mw = g_api.class_get_method_from_name(cCam, "get_pixelWidth", 0);
        const MethodInfo* mh = g_api.class_get_method_from_name(cCam, "get_pixelHeight", 0);
        Il2CppObject* rw = mw ? g_api.runtime_invoke(mw, cam, nullptr, nullptr) : nullptr;
        Il2CppObject* rh = mh ? g_api.runtime_invoke(mh, cam, nullptr, nullptr) : nullptr;
        int iw = rw ? *(int*)((char*)rw + 0x10) : -1;
        int ih = rh ? *(int*)((char*)rh + 0x10) : -1;
        (void)pw; (void)ph;
        L("camera=%p pixelWidth=%d pixelHeight=%d", cam, iw, ih);
        const MethodInfo* mr = g_api.class_get_method_from_name(cCam, "get_pixelRect", 0);
        if (mr) {
            Il2CppObject* r = g_api.runtime_invoke(mr, cam, nullptr, nullptr);
            if (r) {
                float* f = (float*)((char*)r + 0x10);
                L("camera pixelRect = x=%.1f y=%.1f w=%.1f h=%.1f", f[0], f[1], f[2], f[3]);
            } else L("camera pixelRect -> null");
        } else L("camera get_pixelRect not found");
        const MethodInfo* mvp = g_api.class_get_method_from_name(cCam, "get_targetTexture", 0);
        if (mvp) {
            Il2CppObject* t = g_api.runtime_invoke(mvp, cam, nullptr, nullptr);
            L("camera targetTexture=%p", (void*)t);
        }
    }
    L("== done ==");
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        g_log = fopen("D:\\deepseek\\other\\mortuus_mod\\out\\screen.log", "w");
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
