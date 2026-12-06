#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <stdio.h>
#include <algorithm>

using namespace Gdiplus;
static HMODULE g_self = nullptr;
static FILE* g_log = nullptr;

static void Tap(WORD vk, int holdMs = 80, int waitMs = 260) {
    INPUT in[2]{};
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = vk;
    in[0].ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    SendInput(1, &in[0], sizeof(INPUT)); Sleep(holdMs);
    in[1] = in[0]; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &in[1], sizeof(INPUT)); Sleep(waitMs);
}

static void ClickAt(int x, int y) {
    SetCursorPos(x, y);
    Sleep(80);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    Sleep(60);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    Sleep(260);
}

static int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0; GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    ImageCodecInfo* pInfo = (ImageCodecInfo*)malloc(size);
    if (!pInfo) return -1;
    GetImageEncoders(num, size, pInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pInfo[j].MimeType, format) == 0) { *pClsid = pInfo[j].Clsid; free(pInfo); return (int)j; }
    }
    free(pInfo); return -1;
}

static void CaptureScreen(const wchar_t* path) {
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    HDC hdcScreen = GetDC(nullptr), hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hbm = CreateCompatibleBitmap(hdcScreen, w, h);
    HGDIOBJ old = SelectObject(hdcMem, hbm);
    BitBlt(hdcMem, 0, 0, w, h, hdcScreen, 0, 0, SRCCOPY | CAPTUREBLT);
    SelectObject(hdcMem, old);
    Bitmap bmp(hbm, nullptr); CLSID clsid{};
    if (GetEncoderClsid(L"image/png", &clsid) >= 0) bmp.Save(path, &clsid, nullptr);
    DeleteObject(hbm); DeleteDC(hdcMem); ReleaseDC(nullptr, hdcScreen);
}

static DWORD WINAPI Worker(LPVOID) {
    typedef HANDLE(WINAPI* pfnSetCtx)(HANDLE);
    pfnSetCtx setCtx = (pfnSetCtx)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext");
    if (setCtx) setCtx((HANDLE)-4);
    GdiplusStartupInput si; ULONG_PTR token = 0; GdiplusStartup(&token, &si, nullptr);
    Sleep(350);
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    float mw = (std::min)(1040.f, (float)w - 60.f), mh = (std::min)(920.f, (float)h - 60.f);
    float mx = (w - mw) * 0.5f, my = (h - mh) * 0.5f;
    // Open menu, click Tab 4 (敌人) sidebar item at i=4
    Tap(VK_INSERT, 80, 320);
    ClickAt((int)(mx + 92.f), (int)(my + 66.f + 16.f + 4.f * 50.f + 22.f));
    CaptureScreen(L"c:\\Users\\cxk\\Desktop\\mortuus\\out\\p10_tab4_enemy.png");
    Tap(VK_INSERT, 80, 220);
    GdiplusShutdown(token);
    if (g_log) { fclose(g_log); g_log = nullptr; }
    FreeLibraryAndExitThread(g_self, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = hMod; DisableThreadLibraryCalls(hMod);
        CloseHandle(CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr));
    }
    return TRUE;
}
