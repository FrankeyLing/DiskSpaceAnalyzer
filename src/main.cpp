#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <cstdlib>
#include <cwctype>
#include <memory>
#include <string>
#include "MainWindow.h"
#include "SelfTest.h"
#include "resource.h"

#pragma comment(linker, "\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

// ---- Global crash handler (vectored exception handler) ----

static void WriteCrashLog(const wchar_t* msg) {
    wchar_t tempPath[MAX_PATH];
    if (GetTempPathW(MAX_PATH, tempPath) == 0) return;
    std::wstring logPath = tempPath;
    if (logPath.back() != L'\\') logPath += L'\\';
    logPath += L"DiskSpaceAnalyzer_crash.log";

    HANDLE hFile = CreateFileW(logPath.c_str(), FILE_APPEND_DATA,
                                FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return;

    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[2048];
    int len = swprintf_s(buf, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] %s\r\n",
                          st.wYear, st.wMonth, st.wDay,
                          st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);
    if (len > 0) {
        DWORD written;
        WriteFile(hFile, buf, static_cast<DWORD>(len * sizeof(wchar_t)), &written, nullptr);
    }
    CloseHandle(hFile);
}

static LONG CALLBACK CrashHandler(PEXCEPTION_POINTERS pExceptionInfo) {
    DWORD code = pExceptionInfo->ExceptionRecord->ExceptionCode;
    PVOID addr = pExceptionInfo->ExceptionRecord->ExceptionAddress;

    wchar_t buf[512];
    swprintf_s(buf, L"CRASH: code=0x%08X, addr=0x%p, tid=%lu",
                code, addr, GetCurrentThreadId());
    WriteCrashLog(buf);

    // Also log stack info
    swprintf_s(buf, L"  RAX=0x%llX RBX=0x%llX RCX=0x%llX RDX=0x%llX",
                pExceptionInfo->ContextRecord->Rax,
                pExceptionInfo->ContextRecord->Rbx,
                pExceptionInfo->ContextRecord->Rcx,
                pExceptionInfo->ContextRecord->Rdx);
    WriteCrashLog(buf);
    swprintf_s(buf, L"  RSP=0x%llX RBP=0x%llX RSI=0x%llX RDI=0x%llX",
                pExceptionInfo->ContextRecord->Rsp,
                pExceptionInfo->ContextRecord->Rbp,
                pExceptionInfo->ContextRecord->Rsi,
                pExceptionInfo->ContextRecord->Rdi);
    WriteCrashLog(buf);
    swprintf_s(buf, L"  RIP=0x%llX",
                pExceptionInfo->ContextRecord->Rip);
    WriteCrashLog(buf);

    return EXCEPTION_CONTINUE_SEARCH; // Let default handler run
}

// Parse the command line for a directory to open at startup. Accepts either
// a quoted path ("D:\Some Folder") or an unquoted one. Returns an empty
// string when the line carries no usable path, so callers fall back to the
// default start directory.
static std::wstring ParseDirectoryArgument(const std::wstring& cmdLine) {
    // Strip leading whitespace.
    size_t i = 0;
    while (i < cmdLine.size() && iswspace(cmdLine[i])) ++i;
    if (i >= cmdLine.size()) return std::wstring();

    // A leading quote delimits the path; anything after the closing quote is
    // ignored, so callers may append flags later without breaking this.
    if (cmdLine[i] == L'"') {
        size_t close = cmdLine.find(L'"', i + 1);
        if (close == std::wstring::npos) return std::wstring();
        return cmdLine.substr(i + 1, close - i - 1);
    }

    // Unquoted: take the rest of the line, trimming trailing whitespace.
    std::wstring path = cmdLine.substr(i);
    while (!path.empty() && iswspace(path.back())) path.pop_back();
    return path;
}

// Only running copies of the installed binary should hold up its upgrade
// or removal. Each window owns one handle, without locking out other windows.
static HANDLE MarkInstalledInstance() {
    wchar_t installed[MAX_PATH] = {};
    DWORD bytes = sizeof(installed);
    if (RegGetValueW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\DiskSpaceAnalyzer.exe",
            nullptr, RRF_RT_REG_SZ, nullptr, installed, &bytes) != ERROR_SUCCESS) return nullptr;
    wchar_t path[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length >= MAX_PATH || _wcsicmp(installed, path) != 0) return nullptr;
    return CreateMutexW(nullptr, FALSE, L"Local\\io.github.FrankeyLing.DiskSpaceAnalyzer.Installed");
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/,
                     LPWSTR lpCmdLine, int nCmdShow) {
    std::unique_ptr<void, decltype(&CloseHandle)> running(MarkInstalledInstance(), CloseHandle);
    std::wstring cmd(lpCmdLine ? lpCmdLine : L"");
    // The Explorer command can pass a folder whose name contains "--test".
    const bool selfTest = cmd == L"/test" || cmd == L"--test";

    // A bare directory argument means "start here". This is how the
    // "Open in New Window" context command hands off to a second process.
    std::wstring initialPath;
    if (!selfTest) initialPath = ParseDirectoryArgument(cmd);
    // Initialize common controls
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icc.dwICC = ICC_WIN95_CLASSES | ICC_LISTVIEW_CLASSES |
                ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    // Initialize COM for IFileDialog (folder browser)
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED |
                                          COINIT_DISABLE_OLE1DDE);

    // Install crash handler to log any unhandled exceptions
    AddVectoredExceptionHandler(1, CrashHandler);
    // Note: COINIT_DISABLE_OLE1DDE avoids blocking on OLE1 DDE
    // which can hang on some Windows configurations.

    // Set process DPI awareness (Per-Monitor V2 for best scaling on Win10+)
    // Use SetProcessDpiAwarenessContext if available (Win10 1607+)
    // Otherwise fall back to SetProcessDPIAware (Vista+)
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        typedef BOOL(WINAPI* SetProcessDpiAwarenessContextFunc)(DPI_AWARENESS_CONTEXT);
        auto pSetProcessDpiAwarenessContext =
            reinterpret_cast<SetProcessDpiAwarenessContextFunc>(
                GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
        if (pSetProcessDpiAwarenessContext) {
            pSetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        } else {
            SetProcessDPIAware();
        }
    }

    // Create and run the application
    MainWindow app(hInstance, initialPath);

    if (!app.Create(nCmdShow)) {
        MessageBoxW(nullptr, L"Failed to create main window.",
                     L"Error", MB_OK | MB_ICONERROR);
        CoUninitialize();
        return 1;
    }

    int result;

    if (selfTest) {
        // Resolve the fixture directory relative to the executable, so the
        // self-test works no matter where the project lives. If the module
        // path is unavailable, fall back to a plain relative name.
        std::wstring fixture = L"FixtureTest";
        wchar_t exePath[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
            std::wstring dir(exePath);
            size_t slash = dir.find_last_of(L"\\/");
            if (slash != std::wstring::npos) {
                fixture = dir.substr(0, slash) + L"\\FixtureTest";
            }
        }
        SelfTest::Run(hInstance, fixture.c_str());
        // Pump remaining messages (WM_QUIT should be the next one)
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        result = static_cast<int>(msg.wParam);
    } else {
        result = app.Run();
    }

    CoUninitialize();
    return result;
}
