@echo off
setlocal enabledelayedexpansion

set "PROJECT_ROOT=%~dp0"
set "SRC_DIR=%PROJECT_ROOT%src"
set "BUILD_DIR=%PROJECT_ROOT%build"
set "EXE_NAME=DiskSpaceAnalyzer.exe"

:: Set up VS 2022 environment
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo ERROR: Failed to set up Visual Studio environment.
    echo Make sure Visual Studio 2022 Community with C++ tools is installed.
    exit /b 1
)

:: Create build directory
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"

:: Change to build directory
pushd "%BUILD_DIR%"

:: Compiler flags
set "CFLAGS=/nologo /c /EHsc /std:c++17 /O2 /Oi /GL /MT /W3 /utf-8"
set "CFLAGS=%CFLAGS% /D NDEBUG /D UNICODE /D _UNICODE"
set "CFLAGS=%CFLAGS% /D _WIN32_WINNT=0x0601"
set "CFLAGS=%CFLAGS% /I"%SRC_DIR%""

echo Compiling...

cl.exe %CFLAGS% "%SRC_DIR%\main.cpp" /Fomain.obj
if errorlevel 1 goto :error

cl.exe %CFLAGS% "%SRC_DIR%\MainWindow.cpp" /FoMainWindow.obj
if errorlevel 1 goto :error

cl.exe %CFLAGS% "%SRC_DIR%\TabBar.cpp" /FoTabBar.obj
if errorlevel 1 goto :error

cl.exe %CFLAGS% "%SRC_DIR%\DirScanner.cpp" /FoDirScanner.obj
if errorlevel 1 goto :error

cl.exe %CFLAGS% "%SRC_DIR%\FileUtils.cpp" /FoFileUtils.obj
if errorlevel 1 goto :error

cl.exe %CFLAGS% "%SRC_DIR%\SelfTest.cpp" /FoSelfTest.obj
if errorlevel 1 goto :error

echo.
echo Linking...

set "LDFLAGS=/nologo /MACHINE:X64 /SUBSYSTEM:WINDOWS /LTCG /OPT:REF /OPT:ICF"
set "LIBS=user32.lib gdi32.lib comctl32.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib uuid.lib advapi32.lib kernel32.lib"

link.exe %LDFLAGS% /OUT:"%EXE_NAME%" main.obj MainWindow.obj DirScanner.obj FileUtils.obj SelfTest.obj TabBar.obj %LIBS%
if errorlevel 1 goto :error

popd

:: Copy to project root
copy /Y "%BUILD_DIR%\%EXE_NAME%" "%PROJECT_ROOT%%EXE_NAME%" >nul

echo.
echo =========================================
echo   Build SUCCESS!
echo   Output: %PROJECT_ROOT%%EXE_NAME%
echo =========================================

:: Show size
for %%A in ("%PROJECT_ROOT%%EXE_NAME%") do echo Size: %%~zA bytes

exit /b 0

:error
popd
echo.
echo =========================================
echo   Build FAILED!
echo =========================================
exit /b 1
