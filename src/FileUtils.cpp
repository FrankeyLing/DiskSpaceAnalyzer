#include "FileUtils.h"
#include <cwchar>
#include <cstdio>
#include <sstream>
#include <iomanip>
#include <knownfolders.h>
#include <shlguid.h>
#include <shlobj.h>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")

namespace FileUtils {

std::wstring FormatSize(uint64_t bytes) {
    static const wchar_t* units[] = { L"B", L"KiB", L"MiB", L"GiB", L"TiB", L"PiB" };
    static const int numUnits = sizeof(units) / sizeof(units[0]);

    int unitIndex = 0;
    double size = static_cast<double>(bytes);

    while (size >= 1024.0 && unitIndex < numUnits - 1) {
        size /= 1024.0;
        unitIndex++;
    }

    wchar_t buffer[64];
    if (unitIndex == 0) {
        // Bytes: show as integer
        swprintf_s(buffer, L"%llu %s", bytes, units[unitIndex]);
    } else if (size >= 100.0) {
        swprintf_s(buffer, L"%.0f %s", size, units[unitIndex]);
    } else if (size >= 10.0) {
        swprintf_s(buffer, L"%.1f %s", size, units[unitIndex]);
    } else {
        swprintf_s(buffer, L"%.2f %s", size, units[unitIndex]);
    }

    return buffer;
}

std::wstring FormatFileTime(const FILETIME& ft) {
    SYSTEMTIME stLocal, stUTC;
    FileTimeToSystemTime(&ft, &stUTC);
    SystemTimeToTzSpecificLocalTime(nullptr, &stUTC, &stLocal);

    wchar_t buffer[128];
    // Get date format from locale
    int dateLen = GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE,
                                  &stLocal, nullptr, buffer, 128);
    if (dateLen > 0) {
        dateLen--; // Remove null terminator
        buffer[dateLen] = L' ';

        GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS,
                        &stLocal, nullptr, buffer + dateLen + 1, 128 - dateLen - 1);
    } else {
        swprintf_s(buffer, L"%04d-%02d-%02d %02d:%02d",
                    stLocal.wYear, stLocal.wMonth, stLocal.wDay,
                    stLocal.wHour, stLocal.wMinute);
    }

    return buffer;
}

std::wstring GetFileType(const std::wstring& path, bool isDirectory,
                          const std::wstring& extension) {
    if (isDirectory) {
        return L"Folder";
    }

    // Try to get the file type from the shell
    SHFILEINFOW sfi;
    ZeroMemory(&sfi, sizeof(sfi));
    DWORD_PTR result = SHGetFileInfoW(
        path.c_str(), 0, &sfi, sizeof(sfi),
        SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES);

    if (result && sfi.szTypeName[0] != L'\0') {
        return sfi.szTypeName;
    }

    // Fallback: use the extension
    if (extension.empty()) {
        return L"File";
    }

    std::wstring extUpper = extension;
    // Remove the dot
    if (!extUpper.empty() && extUpper[0] == L'.')
        extUpper = extUpper.substr(1);

    for (auto& c : extUpper)
        c = towupper(c);

    return extUpper + L" File";
}

void OpenInExplorer(const std::wstring& path) {
    if (!PathExists(path))
        return;

    std::wstring explorerCmd = L"/select,\"" + path + L"\"";

    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_DEFAULT;
    sei.lpVerb = L"open";
    sei.lpFile = L"explorer.exe";
    sei.lpParameters = explorerCmd.c_str();
    sei.nShow = SW_SHOWNORMAL;

    ShellExecuteExW(&sei);
}

void OpenCommandPrompt(const std::wstring& directory) {
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_DEFAULT;
    sei.lpVerb = L"open";
    sei.lpFile = L"cmd.exe";
    sei.lpParameters = (L"/k cd /d \"" + directory + L"\"").c_str();
    sei.lpDirectory = directory.c_str();
    sei.nShow = SW_SHOWNORMAL;

    ShellExecuteExW(&sei);
}

void OpenPowerShell(const std::wstring& directory) {
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_DEFAULT;
    sei.lpVerb = L"open";
    sei.lpFile = L"powershell.exe";
    sei.lpParameters = (L"-NoExit -Command \"Set-Location '" + directory + L"'\"").c_str();
    sei.lpDirectory = directory.c_str();
    sei.nShow = SW_SHOWNORMAL;

    ShellExecuteExW(&sei);
}

bool LaunchNewInstance(const std::wstring& directory) {
    // Resolve this module's own path: the new process must be the same exe,
    // not whatever happens to be first on PATH.
    wchar_t exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0)
        return false;

    // Pass the directory as a single quoted argument so spaces survive.
    std::wstring args = L"\"" + directory + L"\"";

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);

    // CreateProcessW may modify the command line buffer, so hand it a
    // writable copy rather than a string literal.
    std::wstring cmdLine = L"\"" + std::wstring(exePath) + L"\" " + args;

    BOOL ok = CreateProcessW(exePath, &cmdLine[0],
                             nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                             &si, &pi);
    if (!ok)
        return false;

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool DeleteToRecycleBin(HWND hwnd, const std::wstring& path) {
    if (!PathExists(path))
        return false;

    // SHFileOperation requires double-null-terminated string
    std::wstring filePath = path;
    filePath.push_back(L'\0');  // Double-null terminate

    SHFILEOPSTRUCTW fos;
    ZeroMemory(&fos, sizeof(fos));
    fos.hwnd = hwnd;
    fos.wFunc = FO_DELETE;
    fos.pFrom = filePath.c_str();
    fos.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
    fos.fAnyOperationsAborted = FALSE;

    int result = SHFileOperationW(&fos);
    return (result == 0 && !fos.fAnyOperationsAborted);
}

int DeleteManyToRecycleBin(HWND hwnd, const std::vector<std::wstring>& paths) {
    if (paths.empty())
        return 0;

    if (paths.size() == 1)
        return DeleteToRecycleBin(hwnd, paths[0]) ? 1 : 0;

    // One shell operation for the whole selection, so one recycle entry and
    // one undo puts everything back. pFrom is a double-null-terminated list
    // of null-terminated paths.
    std::wstring list;
    for (const auto& p : paths) {
        if (p.empty()) continue;
        list += p;
        list.push_back(L'\0');
    }
    if (list.empty())
        return 0;
    list.push_back(L'\0');

    SHFILEOPSTRUCTW fos;
    ZeroMemory(&fos, sizeof(fos));
    fos.hwnd = hwnd;
    fos.wFunc = FO_DELETE;
    fos.pFrom = list.c_str();
    // No FOF_SILENT here either: the shell's progress dialog keeps the UI
    // thread's message pump running for big multi-item operations.
    fos.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION;
    fos.fAnyOperationsAborted = FALSE;

    int result = SHFileOperationW(&fos);
    if (result != 0 || fos.fAnyOperationsAborted)
        return 0;

    int count = 0;
    for (const auto& p : paths) {
        if (!PathExists(p)) ++count;
    }
    return count;
}

bool PermanentDelete(HWND hwnd, const std::wstring& path) {
    if (!PathExists(path))
        return false;

    // Confirm with user
    std::wstring msg = L"Are you sure you want to permanently delete:\n\n"
                       + path +
                       L"\n\nThis action cannot be undone!";

    int response = MessageBoxW(hwnd, msg.c_str(), L"Confirm Permanent Delete",
                                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
    if (response != IDYES)
        return false;

    // SHFileOperation without FOF_ALLOWUNDO is a permanent delete
    std::wstring filePath = path;
    filePath.push_back(L'\0');

    SHFILEOPSTRUCTW fos;
    ZeroMemory(&fos, sizeof(fos));
    fos.hwnd = hwnd;
    fos.wFunc = FO_DELETE;
    fos.pFrom = filePath.c_str();
    fos.fFlags = FOF_WANTNUKEWARNING;
    fos.fAnyOperationsAborted = FALSE;

    int result = SHFileOperationW(&fos);
    if (result != 0 || fos.fAnyOperationsAborted)
        return false;

    // Also try to really delete (SHFileOperation may move to recycle bin on some systems)
    // Use DeleteFileW / RemoveDirectoryW as fallback for permanent deletion
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return true; // Already deleted by SHFileOperation

    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        // For directories, we need to delete recursively
        // SHFileOperation should have handled this, but as a fallback:
        // Use a second SHFileOperation without FOF_ALLOWUNDO
        std::wstring path2 = path;
        path2.push_back(L'\0');
        SHFILEOPSTRUCTW fos2;
        ZeroMemory(&fos2, sizeof(fos2));
        fos2.hwnd = nullptr;
        fos2.wFunc = FO_DELETE;
        fos2.pFrom = path2.c_str();
        fos2.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI;
        SHFileOperationW(&fos2);
    } else {
        DeleteFileW(path.c_str());
    }

    return true;
}

int PermanentDeleteMany(HWND hwnd, const std::vector<std::wstring>& paths) {
    if (paths.empty())
        return 0;
    if (paths.size() == 1)
        return PermanentDelete(hwnd, paths[0]) ? 1 : 0;

    // One confirmation for the whole selection, naming what will go.
    std::wstring msg = L"Are you sure you want to permanently delete these "
                       + std::to_wstring(paths.size()) + L" items?\n\n";
    const size_t kMaxListed = 12;
    for (size_t i = 0; i < paths.size() && i < kMaxListed; ++i) {
        msg += paths[i];
        msg += L"\n";
    }
    if (paths.size() > kMaxListed) {
        msg += L"... and " + std::to_wstring(paths.size() - kMaxListed)
             + L" more\n";
    }
    msg += L"\nThis action cannot be undone!";

    int response = MessageBoxW(hwnd, msg.c_str(), L"Confirm Permanent Delete",
                                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
    if (response != IDYES)
        return 0;

    // One shell operation for all of them. Flags chosen to avoid the 1.2.0
    // freeze: without FOF_ALLOWUNDO the delete is already permanent (bypass
    // recycle bin). Dropping FOF_SILENT lets the shell show its progress
    // dialog, which runs a message pump and keeps the main window alive
    // instead of being flagged "not responding" while large trees are deleted.
    std::wstring list;
    for (const auto& p : paths) {
        if (p.empty()) continue;
        list += p;
        list.push_back(L'\0');
    }
    if (list.empty())
        return 0;
    list.push_back(L'\0');

    SHFILEOPSTRUCTW fos;
    ZeroMemory(&fos, sizeof(fos));
    fos.hwnd = hwnd;
    fos.wFunc = FO_DELETE;
    fos.pFrom = list.c_str();
    fos.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI;
    fos.fAnyOperationsAborted = FALSE;

    int result = SHFileOperationW(&fos);

    int count = 0;
    for (const auto& p : paths) {
        if (!PathExists(p)) ++count;
    }
    // If the shell refused outright and nothing disappeared, fall back to
    // per-item removal so one locked entry does not block the rest.
    if (result != 0 && count == 0) {
        for (const auto& p : paths) {
            DWORD attrs = GetFileAttributesW(p.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES) { ++count; continue; }
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
                std::wstring one = p;
                one.push_back(L'\0');
                one.push_back(L'\0');
                SHFILEOPSTRUCTW f2;
                ZeroMemory(&f2, sizeof(f2));
                f2.hwnd = nullptr;
                f2.wFunc = FO_DELETE;
                f2.pFrom = one.c_str();
                f2.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI;
                if (SHFileOperationW(&f2) == 0 && !PathExists(p)) ++count;
            } else if (DeleteFileW(p.c_str()) || !PathExists(p)) {
                ++count;
            }
        }
    }
    return count;
}

void ShowPropertiesMany(HWND hwnd, const std::vector<std::wstring>& paths) {
    if (paths.empty())
        return;
    if (paths.size() == 1) {
        ShowProperties(hwnd, paths[0]);
        return;
    }

    // Build a shell data object holding every selected path, then let the
    // shell show its multi-item property sheet.
    std::vector<PIDLIST_ABSOLUTE> pidls;
    pidls.reserve(paths.size());
    for (const auto& p : paths) {
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(SHParseDisplayName(p.c_str(), nullptr, &pidl, 0, nullptr)) && pidl)
            pidls.push_back(pidl);
    }
    if (pidls.empty()) {
        ShowProperties(hwnd, paths[0]);
        return;
    }

    std::vector<PCUITEMID_CHILD> children;
    children.reserve(pidls.size());
    for (auto* pidl : pidls) {
        children.push_back(ILFindLastID(pidl));
    }

    // The parent folder of the first item owns the child PIDLs. For the
    // shell IDList Array to be valid, all items normally share a parent; if
    // they do not, fall back to individual dialogs.
    bool sameParent = true;
    std::wstring parent0 = GetParentPath(paths[0]);
    for (size_t i = 1; i < paths.size(); ++i) {
        if (_wcsicmp(GetParentPath(paths[i]).c_str(), parent0.c_str()) != 0) {
            sameParent = false;
            break;
        }
    }

    bool shown = false;
    if (sameParent) {
        PIDLIST_ABSOLUTE parentPidl = nullptr;
        if (SUCCEEDED(SHParseDisplayName(parent0.c_str(), nullptr, &parentPidl, 0, nullptr))
            && parentPidl) {
            IDataObject* pdo = nullptr;
            HRESULT hr = SHCreateDataObject(parentPidl, static_cast<UINT>(children.size()),
                                             children.data(), nullptr,
                                             IID_PPV_ARGS(&pdo));
            CoTaskMemFree(parentPidl);
            if (SUCCEEDED(hr) && pdo) {
                if (SUCCEEDED(SHMultiFileProperties(pdo, 0)))
                    shown = true;
                pdo->Release();
            }
        }
    }

    for (auto* pidl : pidls) CoTaskMemFree(pidl);

    if (!shown) {
        for (const auto& p : paths) ShowProperties(hwnd, p);
    }
}

void ShowProperties(HWND hwnd, const std::wstring& path) {
    if (!PathExists(path))
        return;

    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_INVOKEIDLIST | SEE_MASK_FLAG_NO_UI;
    sei.hwnd = hwnd;
    sei.lpVerb = L"properties";
    sei.lpFile = path.c_str();
    sei.nShow = SW_SHOW;

    ShellExecuteExW(&sei);
}

void CopyToClipboard(HWND hwnd, const std::wstring& text) {
    if (!OpenClipboard(hwnd))
        return;

    EmptyClipboard();

    size_t byteSize = (text.length() + 1) * sizeof(wchar_t);
    HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, byteSize);
    if (hGlobal) {
        wchar_t* pData = static_cast<wchar_t*>(GlobalLock(hGlobal));
        if (pData) {
            wmemcpy(pData, text.c_str(), text.length() + 1);
            GlobalUnlock(hGlobal);
        }
        SetClipboardData(CF_UNICODETEXT, hGlobal);
    }

    CloseClipboard();
}

bool RenameItem(HWND hwnd, const std::wstring& oldPath, std::wstring& newPath) {
    if (!PathExists(oldPath))
        return false;

    // Use IFileOperation for modern rename (Vista+)
    // For simplicity, use MoveFileW as primary method
    std::wstring parentDir = GetParentPath(oldPath);
    std::wstring newName;

    // Simple rename: ask for new name via a small dialog
    // Extract just the filename
    size_t lastSlash = oldPath.find_last_of(L'\\');
    std::wstring oldName = (lastSlash != std::wstring::npos)
                            ? oldPath.substr(lastSlash + 1)
                            : oldPath;

    // Use a simple input dialog approach
    // For a real app, we'd use a proper dialog; using a simple MessageBox approach
    // or in-place editing on the ListView.

    // For now, implement a basic rename using a simple approach:
    // Construct new path by keeping parent directory and changing name
    // The caller will handle the actual rename logic

    newPath = oldPath;
    return true;
}

std::wstring BrowseForFolder(HWND hwnd, const std::wstring& title) {
    // Use the modern IFileDialog (Vista+) for folder selection
    std::wstring result;

    IFileDialog* pfd = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                                   CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&pfd));
    if (FAILED(hr)) {
        // Fallback to legacy SHBrowseForFolder
        BROWSEINFOW bi;
        ZeroMemory(&bi, sizeof(bi));
        bi.hwndOwner = hwnd;
        bi.lpszTitle = title.c_str();
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE |
                      BIF_EDITBOX | BIF_USENEWUI;

        PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
        if (pidl) {
            wchar_t path[MAX_PATH];
            if (SHGetPathFromIDListW(pidl, path)) {
                result = path;
            }
            CoTaskMemFree(pidl);
        }
        return result;
    }

    // Configure for folder selection
    DWORD flags;
    pfd->GetOptions(&flags);
    pfd->SetOptions(flags | FOS_PICKFOLDERS);
    pfd->SetTitle(title.c_str());

    hr = pfd->Show(hwnd);
    if (SUCCEEDED(hr)) {
        IShellItem* psi = nullptr;
        hr = pfd->GetResult(&psi);
        if (SUCCEEDED(hr)) {
            PWSTR pszPath = nullptr;
            hr = psi->GetDisplayName(SIGDN_FILESYSPATH, &pszPath);
            if (SUCCEEDED(hr)) {
                result = pszPath;
                CoTaskMemFree(pszPath);
            }
            psi->Release();
        }
    }

    pfd->Release();
    return result;
}

std::wstring GetParentPath(const std::wstring& path) {
    if (path.empty())
        return path;

    // Remove trailing backslash
    std::wstring clean = path;
    while (!clean.empty() && clean.back() == L'\\')
        clean.pop_back();

    // Find last backslash
    size_t pos = clean.find_last_of(L'\\');
    if (pos == std::wstring::npos)
        return L""; // No parent (root of current drive?

    // Check if this is a drive root (e.g., "C:\")
    if (pos == clean.length() - 1 || pos == 2) {
        // Might be drive root
        return clean.substr(0, pos + 1);
    }

    return clean.substr(0, pos);
}

bool PathExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES);
}

bool IsDirectory(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) &&
           (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring NormalizePath(const std::wstring& path) {
    std::wstring p = path;

    // Strip leading/trailing whitespace
    size_t start = p.find_first_not_of(L" \t\r\n");
    size_t end = p.find_last_not_of(L" \t\r\n");
    if (start == std::wstring::npos) return L"";
    p = p.substr(start, end - start + 1);

    // Strip surrounding quotes
    if (p.size() >= 2 && p.front() == L'"' && p.back() == L'"')
        p = p.substr(1, p.size() - 2);

    // Expand drive-relative "D:" to "D:\"
    if (p.size() == 2 && iswalpha(p[0]) && p[1] == L':')
        p += L'\\';

    // Trim trailing backslashes, but keep drive root "D:\"
    while (p.size() > 3 && p.back() == L'\\')
        p.pop_back();

    return p;
}

std::wstring GetExtension(const std::wstring& path) {
    size_t dotPos = path.find_last_of(L'.');
    size_t slashPos = path.find_last_of(L'\\');

    if (dotPos == std::wstring::npos || dotPos == path.length() - 1)
        return L"";

    if (slashPos != std::wstring::npos && dotPos < slashPos)
        return L"";

    std::wstring ext = path.substr(dotPos);
    for (auto& c : ext)
        c = towlower(c);

    return ext;
}

void LogToFile(const std::wstring& message) {
    // Log to %TEMP%\DiskSpaceAnalyzer.log
    wchar_t tempPath[MAX_PATH];
    if (GetTempPathW(MAX_PATH, tempPath) == 0)
        return;

    std::wstring logPath = tempPath;
    if (logPath.back() != L'\\') logPath += L'\\';
    logPath += L"DiskSpaceAnalyzer.log";

    HANDLE hFile = CreateFileW(logPath.c_str(), FILE_APPEND_DATA,
                                FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
        return;

    // Timestamp
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[2048];
    int len = swprintf_s(buf, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] %s\r\n",
                          st.wYear, st.wMonth, st.wDay,
                          st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                          message.c_str());
    if (len > 0) {
        DWORD written;
        WriteFile(hFile, buf, static_cast<DWORD>(len * sizeof(wchar_t)),
                   &written, nullptr);
    }
    CloseHandle(hFile);
}

} // namespace FileUtils
