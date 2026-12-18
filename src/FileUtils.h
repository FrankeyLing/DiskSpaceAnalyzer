#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include <vector>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

namespace FileUtils {

// Format a byte size into human-readable string with appropriate unit.
// Uses binary (1024-based) units: B, KiB, MiB, GiB, TiB.
// e.g., 1536 -> "1.50 KiB"
std::wstring FormatSize(uint64_t bytes);

// Format a FILETIME to a locale-aware date/time string.
// Format: "YYYY-MM-DD HH:MM" or locale equivalent.
std::wstring FormatFileTime(const FILETIME& ft);

// Get the type description for a file (e.g., "Text Document", "Folder").
std::wstring GetFileType(const std::wstring& path, bool isDirectory,
                          const std::wstring& extension);

// Open the specified path in Windows Explorer (and select it if it's a file).
void OpenInExplorer(const std::wstring& path);

// Open a command prompt at the specified directory.
void OpenCommandPrompt(const std::wstring& directory);

// Open PowerShell at the specified directory.
void OpenPowerShell(const std::wstring& directory);

// Launch a second instance of this executable, positioned at the given
// directory. Each call creates an independent process with its own window.
// Returns true if the new process was started.
bool LaunchNewInstance(const std::wstring& directory);

// Delete file/folder to Recycle Bin (with undo support).
// Returns true on success.
bool DeleteToRecycleBin(HWND hwnd, const std::wstring& path);

// Delete several files/folders to the Recycle Bin in one shell operation.
// Entries that no longer exist are skipped. Returns the number deleted.
int DeleteManyToRecycleBin(HWND hwnd, const std::vector<std::wstring>& paths);

// Permanently delete file/folder (bypasses Recycle Bin, no undo).
// Returns true on success.
bool PermanentDelete(HWND hwnd, const std::wstring& path);

// Permanently delete several files/folders after ONE confirmation dialog.
// Returns the number deleted.
int PermanentDeleteMany(HWND hwnd, const std::vector<std::wstring>& paths);

// Show the Windows Properties dialog for a file/folder.
void ShowProperties(HWND hwnd, const std::wstring& path);

// Show the shell's multi-item Properties sheet for several paths (falls back
// to opening each item's own dialog if the shell sheet is unavailable).
void ShowPropertiesMany(HWND hwnd, const std::vector<std::wstring>& paths);

// Copy text to clipboard.
void CopyToClipboard(HWND hwnd, const std::wstring& text);

// Rename a file/folder interactively (using IFileOperation or simple dialog).
// Returns true if renamed successfully.
bool RenameItem(HWND hwnd, const std::wstring& oldPath, std::wstring& newPath);

// Browse for a folder using the modern IFileDialog.
// Returns empty string if cancelled.
std::wstring BrowseForFolder(HWND hwnd, const std::wstring& title);

// Get the parent directory of a path.
std::wstring GetParentPath(const std::wstring& path);

// Check if a path exists and is accessible.
bool PathExists(const std::wstring& path);

// Check if a path is a directory.
bool IsDirectory(const std::wstring& path);

// Normalize a user-entered path: strip surrounding quotes/whitespace,
// expand drive-relative "D:" to "D:\", trim trailing backslashes (except root).
std::wstring NormalizePath(const std::wstring& path);

// Get the file extension (including dot, lowercase).
std::wstring GetExtension(const std::wstring& path);

// Append a line to the crash/debug log file.
void LogToFile(const std::wstring& message);

} // namespace FileUtils
