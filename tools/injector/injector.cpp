// mortuus injector — OpenProcess + VirtualAllocEx + CreateRemoteThread(LoadLibraryW)
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string>
#include <vector>

static DWORD FindPid(const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{sizeof(pe)};
    DWORD pid = 0;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, name) == 0) { pid = pe.th32ProcessID; break; }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

static bool Inject(DWORD pid, const std::wstring& dll, std::wstring& err) {
    HANDLE h = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!h) { err = L"OpenProcess failed " + std::to_wstring(GetLastError()); return false; }
    size_t bytes = (dll.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(h, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) { err = L"VirtualAllocEx failed " + std::to_wstring(GetLastError()); CloseHandle(h); return false; }
    if (!WriteProcessMemory(h, remote, dll.c_str(), bytes, nullptr)) {
        err = L"WriteProcessMemory failed " + std::to_wstring(GetLastError());
        VirtualFreeEx(h, remote, 0, MEM_RELEASE); CloseHandle(h); return false;
    }
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    FARPROC loadLib = GetProcAddress(k32, "LoadLibraryW");
    HANDLE th = CreateRemoteThread(h, nullptr, 0, (LPTHREAD_START_ROUTINE)loadLib, remote, 0, nullptr);
    if (!th) {
        err = L"CreateRemoteThread failed " + std::to_wstring(GetLastError());
        VirtualFreeEx(h, remote, 0, MEM_RELEASE); CloseHandle(h); return false;
    }
    WaitForSingleObject(th, 15000);
    DWORD code = 0;
    GetExitCodeThread(th, &code);
    CloseHandle(th);
    VirtualFreeEx(h, remote, 0, MEM_RELEASE);
    CloseHandle(h);
    if (code == 0) { err = L"LoadLibraryW returned 0 (architecture mismatch or missing dependency)"; return false; }
    wprintf(L"[inject] ok pid=%lu hmod=0x%lX\n", pid, code);
    return true;
}

int wmain(int argc, wchar_t** argv) {
    DWORD pid = 0;
    std::wstring dll, name = L"Mortuus.exe";
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--pid" && i + 1 < argc) pid = (DWORD)_wtoi(argv[++i]);
        else if (a == L"--name" && i + 1 < argc) name = argv[++i];
        else if (a == L"--dll" && i + 1 < argc) dll = argv[++i];
        else dll = a;
    }
    if (dll.empty()) { wprintf(L"usage: injector.exe <dll> [--pid N] [--name EXE]\n"); return 2; }
    wchar_t full[MAX_PATH]{};
    if (!GetFullPathNameW(dll.c_str(), MAX_PATH, full, nullptr)) return 2;
    if (GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES) {
        wprintf(L"[inject] dll not found: %ls\n", full);
        return 2;
    }
    if (!pid) {
        pid = FindPid(name.c_str());
        if (!pid) { wprintf(L"[inject] process not found: %ls\n", name.c_str()); return 3; }
    }
    wprintf(L"[inject] pid=%lu dll=%ls\n", pid, full);
    std::wstring err;
    if (!Inject(pid, full, err)) { wprintf(L"[inject] FAILED: %ls\n", err.c_str()); return 4; }
    return 0;
}

