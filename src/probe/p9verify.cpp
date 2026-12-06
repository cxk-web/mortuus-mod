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

    L("== p9verify start ==");
    Sleep(450);

    // Ensure game window is foreground before menu navigation
    HWND gw = FindWindowW(L"UnityWndClass", nullptr);
    if (gw) { SetForegroundWindow(gw); Sleep(150); }

    // Open menu -> Tab 4 (敌人): capture HP box UI (9999999 cap + edit box)
    Tap(VK_INSERT, 70, 320);
    for (int i = 0; i < 4; ++i) Tap(VK_TAB, 65, 160);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p9_tab4_enemy.png");

    // Tab 6 (玩家): test Self Points Mul patch (Row 2) + Infinite Points ON -> OFF restore
    Tap(VK_TAB, 65, 160);
    Tap(VK_TAB, 65, 180);
    Tap(VK_DOWN, 55, 90);
    Tap(VK_DOWN, 55, 90);
    Tap(VK_RIGHT, 65, 350); // selfPointsMul > 1.0 -> triggers ApplySelfPointsMul patch
    Tap(VK_DOWN, 55, 90);
    Tap(VK_DOWN, 55, 90);
    Tap(VK_DOWN, 55, 90);
    Tap(VK_SPACE, 70, 420); // Infinite Points ON
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p9_tab6_player.png");
    Tap(VK_SPACE, 70, 420); // Infinite Points OFF -> triggers RestoreScoreState + MT_REFRESH_SCORE
    Tap(VK_UP, 55, 90);
    Tap(VK_UP, 55, 90);
    Tap(VK_UP, 55, 90);
    Tap(VK_LEFT, 65, 350); // restore selfPointsMul back to 1.0 cleanly

    // Tab 8 (配置): confirm 9th tab + 4 buttons
    Tap(VK_TAB, 65, 160);
    Tap(VK_TAB, 65, 180);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p9_tab8_cfg.png");

    // Close menu -> return to clean state
    Tap(VK_INSERT, 70, 260);
    L("== p9verify done ==");

    GdiplusShutdown(token);
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = hMod;
        DisableThreadLibraryCalls(hMod);
        g_log = fopen("c:\\Users\\cxk\\Desktop\\mortuus\\out\\p9verify.log", "w");
        CloseHandle(CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr));
    }
    return TRUE;
}
