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

    L("== p2verify start ==");
    Sleep(400);

    // 1. Open menu (Tab 0) -> switch to Tab 2 (武器)
    Tap(VK_INSERT, 70, 350);
    Tap(VK_TAB, 70, 220);
    Tap(VK_TAB, 70, 300);
    // Toggle 覆盖元素触发概率 (row index 8 on Tab 2)
    for (int i = 0; i < 8; ++i) Tap(VK_DOWN, 60, 120);
    Tap(VK_SPACE, 70, 350);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p2_tab2.png");

    // 2. Tab 3 (敌人): adjust zombieHpMul, toggle oneHitKill ON then OFF, trigger killAll
    Tap(VK_TAB, 70, 300);
    // row 0 = 僵尸血量倍率 -> increase
    Tap(VK_RIGHT, 60, 150);
    Tap(VK_RIGHT, 60, 350);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p2_tab3.png");
    // row 2 = 一击必杀
    Tap(VK_DOWN, 60, 120);
    Tap(VK_DOWN, 60, 120);
    Tap(VK_SPACE, 70, 400); // ON
    Tap(VK_SPACE, 70, 250); // OFF (keep clean)
    // row 5 = 立即清光本回合僵尸
    Tap(VK_DOWN, 60, 120);
    Tap(VK_DOWN, 60, 120);
    Tap(VK_DOWN, 60, 120);
    Tap(VK_SPACE, 70, 400);

    // 3. Tab 4 (波次): enable waveCountOn (row 4) and eliteCountOn (row 6)
    Tap(VK_TAB, 70, 300);
    for (int i = 0; i < 4; ++i) Tap(VK_DOWN, 60, 120);
    Tap(VK_SPACE, 70, 350); // waveCountOn = 1
    Tap(VK_DOWN, 60, 120);
    Tap(VK_DOWN, 60, 120);
    Tap(VK_SPACE, 70, 350); // eliteCountOn = 1
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p2_tab4.png");

    // 4. Tab 6 (卡牌): capture, test reroll, test grant all 41 cards, wait, capture again
    Tap(VK_TAB, 70, 220);
    Tap(VK_TAB, 70, 350);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p2_tab6.png");
    // row 11 = 随机拿一张, row 12 = 触发/重Roll抽卡, row 13 = 拿取全部卡牌
    for (int i = 0; i < 12; ++i) Tap(VK_DOWN, 60, 110);
    Tap(VK_SPACE, 70, 350); // reroll riq(3)
    Tap(VK_DOWN, 60, 120);
    Tap(VK_SPACE, 70, 350); // 拿取全部卡牌
    L("waiting 8500ms for all cards batch...");
    Sleep(8500);
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p2_tab6_after.png");

    // 5. Close menu & test jump + double jump
    Tap(VK_INSERT, 70, 350);
    L("testing jump + double jump...");
    Tap(VK_SPACE, 60, 500);
    Tap(VK_SPACE, 50, 90);
    Tap(VK_SPACE, 60, 500);
    Tap(VK_SPACE, 60, 400);
    L("== p2verify done ==");

    GdiplusShutdown(token);
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        char lp[256]; wsprintfA(lp, "c:\\Users\\cxk\\Desktop\\mortuus\\out\\p2verify_%p.log", (void*)h);
        g_log = fopen(lp, "w");
        CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    }
    return TRUE;
}
