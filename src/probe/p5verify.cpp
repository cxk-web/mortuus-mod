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

static void Tap(WORD vk, int holdMs = 65, int waitMs = 150) {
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

    L("== p5verify start ==");
    Sleep(450);

    // 1. Open menu -> Tab 0 (视觉)
    Tap(VK_INSERT, 70, 320);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p5_tab0.png");

    // 2. Tab 1 (自瞄) -> enable 开启自瞄 (Row 0)
    Tap(VK_TAB, 70, 220);
    Tap(VK_SPACE, 70, 320);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p5_tab1_aim.png");

    // 3. Tab 2 (子弹追踪) -> enable 开启子弹追踪 (Row 0)
    Tap(VK_TAB, 70, 220);
    Tap(VK_SPACE, 70, 380);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p5_tab2_bt.png");

    // 4. Tab 3 (武器) -> show 重置 buttons
    Tap(VK_TAB, 70, 260);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p5_tab3_wpn.png");

    // 5. Tab 4 (敌人) -> navigate down 6 rows to 覆盖僵尸 Buff 掉落概率 and enable it
    Tap(VK_TAB, 70, 260);
    for (int i = 0; i < 6; ++i) Tap(VK_DOWN, 55, 100);
    Tap(VK_SPACE, 70, 380);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p5_tab4_enemy.png");

    // 6. Close menu -> capture HUD with FOV circles, target snaplines, and cover visibility ESP
    Tap(VK_INSERT, 70, 650);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p5_hud.png");

    L("== p5verify done ==");
    GdiplusShutdown(token);
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        g_log = fopen("c:\\Users\\cxk\\Desktop\\mortuus\\out\\p5verify.log", "w");
        HANDLE th = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    }
    return TRUE;
}
