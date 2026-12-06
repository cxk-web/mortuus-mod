#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <stdio.h>

using namespace Gdiplus;

static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;

static void L(const char* fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}

static void Tap(WORD vk, int holdMs = 70, int waitMs = 180) {
    INPUT in[2]{};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wVk = vk;
    in[0].ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    SendInput(1, &in[0], sizeof(INPUT));
    Sleep(holdMs);
    in[1] = in[0];
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &in[1], sizeof(INPUT));
    Sleep(waitMs);
}

static int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    ImageCodecInfo* pInfo = (ImageCodecInfo*)malloc(size);
    if (!pInfo) return -1;
    GetImageEncoders(num, size, pInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pInfo[j].MimeType, format) == 0) {
            *pClsid = pInfo[j].Clsid;
            free(pInfo);
            return (int)j;
        }
    }
    free(pInfo);
    return -1;
}

static void CaptureScreen(const wchar_t* path) {
    int w = GetSystemMetrics(SM_CXSCREEN);
    int h = GetSystemMetrics(SM_CYSCREEN);
    HDC hdcScreen = GetDC(nullptr);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hbm = CreateCompatibleBitmap(hdcScreen, w, h);
    HGDIOBJ old = SelectObject(hdcMem, hbm);
    BOOL ok = BitBlt(hdcMem, 0, 0, w, h, hdcScreen, 0, 0, SRCCOPY | CAPTUREBLT);
    SelectObject(hdcMem, old);
    Bitmap bmp(hbm, nullptr);
    CLSID clsid{};
    if (GetEncoderClsid(L"image/png", &clsid) >= 0) {
        Status st = bmp.Save(path, &clsid, nullptr);
        L("shot %ls (%dx%d) bitblt=%d save=%d", path, w, h, (int)ok, (int)st);
    }
    DeleteObject(hbm);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
}

static DWORD WINAPI Worker(LPVOID) {
    typedef HANDLE(WINAPI* pfnSetCtx)(HANDLE);
    pfnSetCtx setCtx = (pfnSetCtx)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext");
    if (setCtx) setCtx((HANDLE)-4);

    GdiplusStartupInput si; ULONG_PTR token = 0;
    GdiplusStartup(&token, &si, nullptr);

    L("== p3verify start ==");
    Sleep(400);

    // 1. Open menu (Tab 0) -> switch to Tab 2 (武器)
    Tap(VK_INSERT, 70, 350);
    Tap(VK_TAB, 70, 220);
    Tap(VK_TAB, 70, 300);

    // Row 2 = 无后坐力, Row 3 = 无扩散 -> toggle both ON
    Tap(VK_DOWN, 60, 120); // row 1
    Tap(VK_DOWN, 60, 120); // row 2
    Tap(VK_SPACE, 70, 250); // 无后坐力 ON
    Tap(VK_DOWN, 60, 120); // row 3
    Tap(VK_SPACE, 70, 500); // 无扩散 ON, wait 500ms for weapon tune & log
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p3_tab2.png");

    // 2. Tab 4 (波次)
    Tap(VK_TAB, 70, 220); // Tab 3
    Tap(VK_TAB, 70, 350); // Tab 4
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p3_tab4.png");

    // 3. Tab 6 (卡牌)
    Tap(VK_TAB, 70, 220); // Tab 5
    Tap(VK_TAB, 70, 350); // Tab 6
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p3_tab6.png");

    // 4. Close menu (keep 无后坐力 & 无扩散 ON so user can shoot right away)
    Tap(VK_INSERT, 70, 400);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p3_hud.png");

    L("== p3verify done ==");
    GdiplusShutdown(token);
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        g_log = fopen("c:\\Users\\cxk\\Desktop\\mortuus\\out\\p3verify.log", "w");
        HANDLE th = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    }
    return TRUE;
}
