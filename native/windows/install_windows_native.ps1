# Nexus Sovereign v3.0.0 — Windows 10/11 Native C++20 Builder & NexusSetup.exe Packager
# Usage: pwsh -ExecutionPolicy Bypass -File .\install_windows_native.ps1 [-OutputExe <path>] [-InstallNow] [-EnableAutostart]
param(
  [switch]$EnableAutostart,
  [switch]$InstallNow,
  [string]$InstallDir = "$env:LOCALAPPDATA\NexusSovereign",
  [string]$OutputExe = ""
)

$ErrorActionPreference = "Stop"
Write-Host "[Nexus Windows C++20] Verificando toolchain nativa (vswhere + CMake + NSIS)..." -ForegroundColor Cyan

function Assert-Tool($name, $installHint) {
  if (-not (Get-Command $name -ErrorAction SilentlyContinue)) {
    throw "Herramienta faltante: $name. $installHint"
  }
}

Assert-Tool "cmake" "Instala CMake 3.20+ (winget install Kitware.CMake)"

# Locate Visual Studio Build Tools automatically via vswhere.exe
$VsWhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$VsInstallPath = ""
if (Test-Path $VsWhere) {
  $VsInstallPath = (& $VsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
  if ($VsInstallPath) {
    Write-Host "[Nexus] Visual Studio Build Tools detectado: $VsInstallPath" -ForegroundColor Green
  }
}
if (-not $VsInstallPath -and -not (Get-Command "cl.exe" -ErrorAction SilentlyContinue)) {
  throw "No se detecto compilador MSVC C++20. Instala Visual Studio Build Tools (workload Desktop C++)."
}

$ScriptRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir = Join-Path $ScriptRoot "build-release"
Write-Host "[Nexus] Compilando NexusNative.exe (C++20 Release Win32)..." -ForegroundColor Cyan
cmake -S $ScriptRoot -B $BuildDir -A x64
cmake --build $BuildDir --config Release

$ExePath = Join-Path $BuildDir "Release\NexusNative.exe"
if (-not (Test-Path $ExePath)) {
  $ExePath = Join-Path $BuildDir "NexusNative.exe"
}
if (-not (Test-Path $ExePath)) {
  throw "No se encontro NexusNative.exe tras la compilacion."
}

$SetupExePath = Join-Path $BuildDir "NexusSetup.exe"
$NsisCmd = Get-Command "makensis" -ErrorAction SilentlyContinue
if (-not $NsisCmd) {
  $DefaultNsis = Join-Path ${env:ProgramFiles(x86)} "NSIS\makensis.exe"
  if (Test-Path $DefaultNsis) { $NsisCmd = Get-Item $DefaultNsis }
}

if ($NsisCmd) {
  Write-Host "[Nexus] Empaquetando NexusSetup.exe con NSIS (Unicode + LZMA)..." -ForegroundColor Cyan
  $NsiFile = Join-Path $ScriptRoot "NexusSetup.nsi"
  & $NsisCmd.Source "/DNEXUS_EXE_SOURCE=$ExePath" "/DNEXUS_SETUP_OUT=$SetupExePath" $NsiFile
  if ($LASTEXITCODE -ne 0 -or -not (Test-Path $SetupExePath)) {
    throw "Error compilando NexusSetup.exe con makensis."
  }
} else {
  Write-Host "[Nexus] makensis no detectado: compilando instalador C++20 PE32+ autocontenido..." -ForegroundColor Yellow
  $StubDir = Join-Path $BuildDir "stub-installer"
  New-Item -ItemType Directory -Force -Path $StubDir | Out-Null
  $StubRc = Join-Path $StubDir "payload.rc"
  $EscapedExe = $ExePath.Replace("\", "\\")
  Set-Content -Path $StubRc -Encoding ASCII -Value ("101 RCDATA `"$EscapedExe`"")
  $StubCpp = Join-Path $StubDir "NexusSetupStub.cpp"
  $StubSource = @(
    "#define UNICODE",
    "#define _UNICODE",
    "#define WIN32_LEAN_AND_MEAN",
    "#include <windows.h>",
    "#include <shlobj.h>",
    "#include <shellapi.h>",
    "#include <string>",
    "#pragma comment(lib, \"shell32.lib\")",
    "#pragma comment(lib, \"ole32.lib\")",
    "#pragma comment(lib, \"advapi32.lib\")",
    "int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {",
    "  PWSTR localApp = nullptr;",
    "  if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localApp)) || !localApp) return 1;",
    "  std::wstring dir = std::wstring(localApp) + L\"\\NexusSovereign\";",
    "  CoTaskMemFree(localApp);",
    "  SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);",
    "  HRSRC res = FindResourceW(hInst, MAKEINTRESOURCEW(101), RT_RCDATA);",
    "  if (!res) return 2;",
    "  HGLOBAL hMem = LoadResource(hInst, res);",
    "  DWORD sz = SizeofResource(hInst, res);",
    "  const void* ptr = LockResource(hMem);",
    "  if (!ptr || sz == 0) return 3;",
    "  std::wstring targetExe = dir + L\"\\NexusNative.exe\";",
    "  HANDLE f = CreateFileW(targetExe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);",
    "  if (f == INVALID_HANDLE_VALUE) return 4;",
    "  DWORD written = 0;",
    "  WriteFile(f, ptr, sz, &written, nullptr);",
    "  CloseHandle(f);",
    "  HKEY hKey = nullptr;",
    "  if (RegCreateKeyExW(HKEY_CURRENT_USER, L\"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\NexusSovereign\", 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {",
    "    const wchar_t* name = L\"Nexus Sovereign\";",
    "    const wchar_t* ver = L\"3.0.0\";",
    "    RegSetValueExW(hKey, L\"DisplayName\", 0, REG_SZ, reinterpret_cast<const BYTE*>(name), static_cast<DWORD>((wcslen(name)+1)*sizeof(wchar_t)));",
    "    RegSetValueExW(hKey, L\"DisplayVersion\", 0, REG_SZ, reinterpret_cast<const BYTE*>(ver), static_cast<DWORD>((wcslen(ver)+1)*sizeof(wchar_t)));",
    "    RegSetValueExW(hKey, L\"InstallLocation\", 0, REG_SZ, reinterpret_cast<const BYTE*>(dir.c_str()), static_cast<DWORD>((dir.size()+1)*sizeof(wchar_t)));",
    "    RegCloseKey(hKey);",
    "  }",
    "  ShellExecuteW(nullptr, L\"open\", targetExe.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);",
    "  return 0;",
    "}"
  ) -join "`n"
  Set-Content -Path $StubCpp -Encoding UTF8 -Value $StubSource
  $StubCmake = Join-Path $StubDir "CMakeLists.txt"
  Set-Content -Path $StubCmake -Encoding UTF8 -Value (@(
    "cmake_minimum_required(VERSION 3.20)",
    "project(NexusSetupStub LANGUAGES CXX RC)",
    "set(CMAKE_CXX_STANDARD 20)",
    "add_executable(NexusSetup WIN32 NexusSetupStub.cpp payload.rc)"
  ) -join "`n")
  $StubBuild = Join-Path $StubDir "out"
  cmake -S $StubDir -B $StubBuild -A x64
  cmake --build $StubBuild --config Release
  $BuiltStub = Join-Path $StubBuild "Release\NexusSetup.exe"
  if (-not (Test-Path $BuiltStub)) { throw "Fallo compilando stub PE32+ NexusSetup.exe." }
  Copy-Item $BuiltStub $SetupExePath -Force
}

# Copy verified NexusSetup.exe to data/releases/NexusSetup.exe (or -OutputExe)
if (-not $OutputExe) {
  $RepoRoot = Resolve-Path (Join-Path $ScriptRoot "..\..") -ErrorAction SilentlyContinue
  if ($RepoRoot) {
    $ReleasesDir = Join-Path $RepoRoot "data\releases"
  } else {
    $ReleasesDir = Join-Path $ScriptRoot "data\releases"
  }
  New-Item -ItemType Directory -Force -Path $ReleasesDir | Out-Null
  $OutputExe = Join-Path $ReleasesDir "NexusSetup.exe"
} else {
  New-Item -ItemType Directory -Force -Path (Split-Path -Parent $OutputExe) | Out-Null
}
Copy-Item $SetupExePath $OutputExe -Force
Write-Host "[Nexus] Binario PE32+ verificado listo en: $OutputExe" -ForegroundColor Green

if ($InstallNow) {
  New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
  Copy-Item $ExePath (Join-Path $InstallDir "NexusNative.exe") -Force
  $InstalledExe = Join-Path $InstallDir "NexusNative.exe"
  $WshShell = New-Object -ComObject WScript.Shell
  $DesktopLink = Join-Path ([Environment]::GetFolderPath("Desktop")) "Nexus Sovereign.lnk"
  $StartMenuLink = Join-Path ([Environment]::GetFolderPath("Programs")) "Nexus Sovereign.lnk"
  foreach ($lnkPath in @($DesktopLink, $StartMenuLink)) {
    $sc = $WshShell.CreateShortcut($lnkPath)
    $sc.TargetPath = $InstalledExe
    $sc.WorkingDirectory = $InstallDir
    $sc.Description = "Nexus Sovereign Native Host (C++20 Win32)"
    $sc.Save()
  }
  if ($EnableAutostart) {
    $RunKey = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
    Set-ItemProperty -Path $RunKey -Name "NexusSovereign" -Value "`"$InstalledExe`""
  }
}
