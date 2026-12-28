param([string]$Compiler)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

if (-not $Compiler) {
    $command = Get-Command ISCC.exe -CommandType Application -ErrorAction SilentlyContinue
    $Compiler = @(
        $command.Source
        "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
        "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
    ) | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Leaf) } | Select-Object -First 1
}
if (-not $Compiler -or -not (Test-Path -LiteralPath $Compiler -PathType Leaf)) {
    throw 'Install Inno Setup 6 or pass the full path to ISCC.exe using -Compiler.'
}

& "$root\build.cmd"
if ($LASTEXITCODE -ne 0) { throw 'Windows build failed.' }

$version = (Get-Item -LiteralPath "$root\build\DiskSpaceAnalyzer.exe").VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Missing or invalid product version.' }
& $Compiler /Q "$PSScriptRoot\installer.iss"
if ($LASTEXITCODE -ne 0) { throw 'Windows packaging failed.' }

$setup = Get-Item -LiteralPath "$root\build\DiskSpaceAnalyzer-$version-Setup-x64.exe"
if ($setup.VersionInfo.ProductVersion.Trim() -ne "$version.0") {
    throw 'Installer and application versions differ.'
}
Write-Host "Installer: $($setup.FullName)"
