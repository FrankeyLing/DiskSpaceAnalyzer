# Build script for DiskSpaceAnalyzer
# Uses MSVC (Visual Studio 2022) compiler
# Run: powershell -ExecutionPolicy Bypass -File build.ps1

$ErrorActionPreference = "Stop"

# Paths
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$SrcDir = Join-Path $ProjectRoot "src"
$OutDir = Join-Path $ProjectRoot "build"
$ExeName = "DiskSpaceAnalyzer.exe"

# Locate Visual Studio or the standalone Build Tools.
$VSWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$VSRoot = & $VSWhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $VSRoot) { throw "Install the Visual Studio C++ build tools." }
$MSVCRoot = "$VSRoot\VC\Tools\MSVC"

# Detect MSVC version
$MSVCDirs = Get-ChildItem $MSVCRoot -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending
if (-not $MSVCDirs) {
    Write-Error "No MSVC found at $MSVCRoot"
    exit 1
}
$MSVCDir = $MSVCDirs[0].FullName
$HostArch = "x64"
$TargetArch = "x64"
$BinDir = "$MSVCDir\bin\Host$HostArch\$TargetArch"
$ClExe = "$BinDir\cl.exe"

# Detect Windows SDK
$SDKRoot = "C:\Program Files (x86)\Windows Kits\10"
$SDKVersions = Get-ChildItem "$SDKRoot\Include" -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending
if (-not $SDKVersions) {
    Write-Error "No Windows SDK found"
    exit 1
}
$SDKVersion = $SDKVersions[0].Name
$SDKInclude = "$SDKRoot\Include\$SDKVersion"
$SDKLib = "$SDKRoot\Lib\$SDKVersion"
$RcExe = "$SDKRoot\bin\$SDKVersion\$HostArch\rc.exe"

Write-Host "MSVC: $MSVCDir"
Write-Host "SDK: $SDKVersion"
Write-Host ""

if (-not (Test-Path $ClExe)) {
    Write-Error "cl.exe not found at $ClExe"
    exit 1
}

# Create output directory
if (-not (Test-Path $OutDir)) {
    New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
}

# Change to output directory so .obj files land there
Push-Location $OutDir

# Embed the application icon and version from the same resources as build.cmd.
& $RcExe /nologo /i "$ProjectRoot\data" /i "$SDKInclude\um" /i "$SDKInclude\shared" /fo version.res "$SrcDir\version.rc"
if ($LASTEXITCODE -ne 0) {
    Pop-Location
    throw "Resource compilation failed"
}

# Source files
$SourceFiles = @(
    (Join-Path $SrcDir "main.cpp"),
    (Join-Path $SrcDir "MainWindow.cpp"),
    (Join-Path $SrcDir "DirScanner.cpp"),
    (Join-Path $SrcDir "FileUtils.cpp"),
    (Join-Path $SrcDir "SelfTest.cpp"),
    (Join-Path $SrcDir "TabBar.cpp")
)

# Compiler arguments
$CompileArgs = @(
    "/nologo",
    "/c",
    "/EHsc",
    "/std:c++17",
    "/O2",
    "/Oi",
    "/GL",
    "/MT",
    "/W3",
    "/utf-8",
    "/D", "NDEBUG",
    "/D", "UNICODE",
    "/D", "_UNICODE",
    "/D", "_WIN32_WINNT=0x0601",
    "/I", $SrcDir,
    "/I", "$MSVCDir\include",
    "/I", "$SDKInclude\um",
    "/I", "$SDKInclude\ucrt",
    "/I", "$SDKInclude\shared",
    "/I", "$SDKInclude\winrt",
    "/I", "$SDKInclude\cppwinrt"
)

# Compile
$ObjFiles = @()
foreach ($src in $SourceFiles) {
    $name = [System.IO.Path]::GetFileNameWithoutExtension($src)
    Write-Host "Compiling $name.cpp..."
    
    $allArgs = $CompileArgs + @("/Fo$name.obj", $src)
    & $ClExe $allArgs
    if ($LASTEXITCODE -ne 0) {
        Pop-Location
        Write-Error "Compilation failed for $name.cpp"
        exit 1
    }
    $ObjFiles += "$name.obj"
}

# Link
Write-Host ""
Write-Host "Linking..."

$LinkArgs = @(
    "/nologo",
    "/OUT:$ExeName",
    "/MACHINE:X64",
    "/SUBSYSTEM:WINDOWS",
    "/MANIFEST:EMBED",
    "/LTCG",
    "/OPT:REF",
    "/OPT:ICF",
    "/LIBPATH:$MSVCDir\lib\$TargetArch",
    "/LIBPATH:$SDKLib\um\$TargetArch",
    "/LIBPATH:$SDKLib\ucrt\$TargetArch",
    "version.res"
)

# Add all .obj files
$LinkArgs += $ObjFiles

# Add libraries
$LinkArgs += @(
    "user32.lib",
    "gdi32.lib",
    "comctl32.lib",
    "shell32.lib",
    "shlwapi.lib",
    "ole32.lib",
    "oleaut32.lib",
    "uuid.lib",
    "advapi32.lib",
    "kernel32.lib"
)

# The linker also invokes rc.exe to embed the application manifest.
$OriginalPath = $env:PATH
try {
    $env:PATH = "$(Split-Path -Parent $RcExe);$OriginalPath"
    & "$BinDir\link.exe" $LinkArgs
    if ($LASTEXITCODE -ne 0) { throw "Linking failed" }
} finally {
    $env:PATH = $OriginalPath
    Pop-Location
}

# Copy final exe
$BuildExe = Join-Path $OutDir $ExeName
$FinalExe = Join-Path $ProjectRoot $ExeName
Copy-Item $BuildExe $FinalExe -Force

Write-Host ""
Write-Host "========================================="
Write-Host "Build SUCCESS!" -ForegroundColor Green
Write-Host "Output: $FinalExe" -ForegroundColor Green
Write-Host "========================================="

$size = (Get-Item $FinalExe).Length
Write-Host "Size: $([math]::Round($size / 1024, 1)) KB"
