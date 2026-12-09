#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

// In-process self-test harness. Called from winMain if /test flag is set.
// Does NOT require cross-process RPC — tests actual window messages and data.
class SelfTest {
public:
    static void Run(HINSTANCE hInstance, const std::wstring& fixturePath);

private:
    // Result file written to %TEMP%\DSATestResults.log
    static void LogResult(const std::wstring& name, bool pass, const std::wstring& detail);
    static void EndTest(int failed);

    // Test helpers that operate on the running application window
    static bool WaitForTitle(HWND hwnd, const std::wstring& expected, DWORD timeoutMs);
    static bool WaitForItems(HWND lv, int minCount, DWORD timeoutMs);
    static void NavigateTo(HWND main, HWND addr, const std::wstring& path);
    static int  GetItemCount(HWND lv);
    static std::wstring GetWindowTitle(HWND hwnd);
    static int  GetSelectedRow(HWND lv);
    static std::wstring GetItemText(HWND lv, int row, int col);
    static void PostKeyToLV(HWND lv, int vk);
};
