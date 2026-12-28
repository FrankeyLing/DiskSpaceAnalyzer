@echo off
REM ===== DiskSpaceAnalyzer / Visual Studio 2022 x64 =====
setlocal

set "SRC_DIR=%~dp0src"
set "EXE_NAME=DiskSpaceAnalyzer.exe"

echo === Locating MSVC ===
set "MSVC="
for /f "usebackq delims=" %%V in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do set "VS=%%V"
if not defined VS (
    echo [ERR] vswhere did not find Visual Studio.
    exit /b 1
)
echo   VS = %VS%

REM Find newest MSVC toolset
set "TOOLS=%VS%\VC\Tools\MSVC"
for /f "delims=" %%T in ('dir /b /o-n "%TOOLS%" 2^>nul') do (
    if not defined MSVC set "MSVC=%TOOLS%\%%T"
)
if not defined MSVC (
    echo [ERR] No MSVC toolset found.
    exit /b 1
)
echo   Toolset = %MSVC%

set "BIN=%MSVC%\bin\Hostx64\x64"

REM Bootstrap vcvars so INCLUDE/LIB/PATH are complete
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo [WARN] vcvars64.bat failed; falling back to manual env.
    set "PATH=%BIN%;%PATH%"
    set "INCLUDE=%MSVC%\include;%INCLUDE%"
    set "LIB=%MSVC%\lib\x64;%LIB%"
)

echo.
echo === Checking include availability ===
for %%H in (windows.h commctrl.h commdlg.h shlobj.h shlwapi.h uxtheme.h shellapi.h) do (
    set "FOUND="
    for %%D in ("%INCLUDE:;=" "%") do if exist "%%~D\%%H" set "FOUND=1"
    if defined FOUND (echo   ok      %%H) else (echo   MISSING %%H)
)

echo.
echo === Building ===
pushd "%~dp0"

if not exist build mkdir build
rc.exe /nologo /i "%~dp0data" /fo build\version.res "%SRC_DIR%\version.rc" || goto :error

set "CFLAGS=/nologo /c /EHa /std:c++17 /O2 /Oi /GL /Gy /GR- /W3 /utf-8 /D UNICODE /D _UNICODE /D WIN32 /D _WIN32 /D NDEBUG /D WINVER=0x0601 /D _WIN32_WINNT=0x0601 /Fo"

cl.exe %CFLAGS%"%~dp0main.obj"       "%SRC_DIR%\main.cpp"        || goto :error
cl.exe %CFLAGS%"%~dp0MainWindow.obj" "%SRC_DIR%\MainWindow.cpp"  || goto :error
cl.exe %CFLAGS%"%~dp0DirScanner.obj" "%SRC_DIR%\DirScanner.cpp"  || goto :error
cl.exe %CFLAGS%"%~dp0FileUtils.obj"  "%SRC_DIR%\FileUtils.cpp"   || goto :error
cl.exe %CFLAGS%"%~dp0SelfTest.obj"   "%SRC_DIR%\SelfTest.cpp"    || goto :error
cl.exe %CFLAGS%"%~dp0TabBar.obj"     "%SRC_DIR%\TabBar.cpp"      || goto :error

echo.
echo Linking...
set "LDFLAGS=/nologo /MACHINE:X64 /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /LTCG /OPT:REF /OPT:ICF /OUT:"%EXE_NAME%""
set "LIBS=user32.lib gdi32.lib comctl32.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib uuid.lib advapi32.lib kernel32.lib"

link.exe %LDFLAGS% main.obj MainWindow.obj DirScanner.obj FileUtils.obj SelfTest.obj TabBar.obj build\version.res %LIBS% || goto :error

popd
echo.
echo === BUILD OK: %EXE_NAME% ===
exit /b 0

:error
popd
echo.
echo === BUILD FAILED ===
exit /b 1
