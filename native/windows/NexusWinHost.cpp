// Nexus Sovereign Native Host for Windows 10/11 (Dual-Compiler C++20: MSVC + MinGW-w64)
// Zero external SDK headers required: compiles identically with cl.exe (MSVC) and x86_64-w64-mingw32-g++.
// Features: Dynamic Per-Monitor V2 DPI, DWM Dark/Mica via GetProcAddress, Job Object backend supervisor,
// automatic local TLS certificate trust, Edge App-Mode / WebView2 runtime launch, and System Tray control.

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <objbase.h>

#include <cstdint>
#include <cwchar>
#include <string>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ws2_32.lib")
#endif

namespace {

constexpr wchar_t kWindowClassName[] = L"NexusSovereignNativeHostV3";
constexpr wchar_t kWindowTitle[] = L"Nexus Sovereign";
constexpr wchar_t kLocalHttpsUrl[] = L"https://127.0.0.1:3443/";
constexpr wchar_t kLocalHttpFallback[] = L"http://127.0.0.1:3000/";
constexpr UINT WM_NEXUS_TRAY = WM_APP + 101;
constexpr UINT kTrayIconId = 0x4E58;
constexpr UINT kCmdTrayOpen = 2001;
constexpr UINT kCmdTrayToggle = 2002;
constexpr UINT kCmdTrayRestart = 2003;
constexpr UINT kCmdTrayExit = 2004;

constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
constexpr DWORD kDwmwaSystemBackdropType = 38;
constexpr DWORD kDwmSbtMainWindowMica = 2;

using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);

struct HostState {
  HWND hwnd = nullptr;
  HANDLE jobHandle = nullptr;
  HANDLE backendProcess = nullptr;
  NOTIFYICONDATAW trayData{};
  bool trayInstalled = false;
  bool webview2RuntimeDetected = false;
  bool exiting = false;
  std::wstring activeUrl = kLocalHttpsUrl;
};

HostState g_host;

void EnableDynamicPerMonitorDpi() {
  HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
  if (!hUser32) return;
  auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
  if (fn) {
    // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == (HANDLE)-4
    fn(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4)));
  }
}

void ApplyModernDwmBackdrop(HWND hwnd) {
  HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
  if (!hDwm) return;
  auto fn = reinterpret_cast<DwmSetAttrFn>(GetProcAddress(hDwm, "DwmSetWindowAttribute"));
  if (fn) {
    const BOOL darkMode = TRUE;
    fn(hwnd, kDwmwaUseImmersiveDarkMode, &darkMode, sizeof(darkMode));
    const DWORD backdrop = kDwmSbtMainWindowMica;
    fn(hwnd, kDwmwaSystemBackdropType, &backdrop, sizeof(backdrop));
  }
  FreeLibrary(hDwm);
}

bool ProbeWebView2LoaderDll() {
  HMODULE hWv2 = LoadLibraryW(L"WebView2Loader.dll");
  if (hWv2) {
    FreeLibrary(hWv2);
    return true;
  }
  return false;
}

bool FileExistsW(const std::wstring& path) {
  const DWORD attr = GetFileAttributesW(path.c_str());
  return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring GetExeDirectory() {
  wchar_t buffer[MAX_PATH]{};
  GetModuleFileNameW(nullptr, buffer, MAX_PATH);
  PathRemoveFileSpecW(buffer);
  return std::wstring(buffer);
}

std::wstring GetLocalAppDataDir() {
  PWSTR localApp = nullptr;
  std::wstring basePath = GetExeDirectory();
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localApp)) && localApp) {
    basePath = localApp;
    CoTaskMemFree(localApp);
  }
  const std::wstring dir = basePath + L"\\NexusSovereign";
  SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
  return dir;
}

bool RunHiddenProcessAndWait(const std::wstring& cmdLine, const std::wstring& workDir, DWORD timeoutMs) {
  std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
  mutableCmd.push_back(L'\0');
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  const BOOL ok = CreateProcessW(
      nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
      CREATE_NO_WINDOW, nullptr, workDir.empty() ? nullptr : workDir.c_str(), &si, &pi);
  if (!ok) return false;
  WaitForSingleObject(pi.hProcess, timeoutMs);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return code == 0;
}

bool EnsureLocalTlsCertTrusted(const std::wstring& workDir) {
  const std::wstring certPath = workDir + L"\\data\\certs\\nexus.crt";
  if (!FileExistsW(certPath)) return false;
  const std::wstring marker = GetLocalAppDataDir() + L"\\.tls_cert_imported";
  if (FileExistsW(marker)) return true;
  const std::wstring cmd = L"certutil.exe -user -addstore Root \"" + certPath + L"\"";
  if (RunHiddenProcessAndWait(cmd, workDir, 8000)) {
    HANDLE f = CreateFileW(marker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    return true;
  }
  return false;
}

bool ProbeLocalTcpPort(uint16_t port) {
  SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (s == INVALID_SOCKET) return false;
  u_long nonBlock = 1;
  ioctlsocket(s, FIONBIO, &nonBlock);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
  fd_set wfds;
  FD_ZERO(&wfds);
  FD_SET(s, &wfds);
  timeval tv{};
  tv.tv_sec = 0;
  tv.tv_usec = 250000;
  bool open = false;
  if (select(0, nullptr, &wfds, nullptr, &tv) > 0) {
    int soErr = 0;
    int len = sizeof(soErr);
    if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &len) == 0 && soErr == 0) {
      open = true;
    }
  }
  closesocket(s);
  return open;
}

void StopLocalNexusEngine() {
  if (g_host.backendProcess) {
    TerminateProcess(g_host.backendProcess, 0);
    WaitForSingleObject(g_host.backendProcess, 2000);
    CloseHandle(g_host.backendProcess);
    g_host.backendProcess = nullptr;
  }
  if (g_host.jobHandle) {
    CloseHandle(g_host.jobHandle);
    g_host.jobHandle = nullptr;
  }
}

bool StartLocalNexusEngine() {
  StopLocalNexusEngine();

  g_host.jobHandle = CreateJobObjectW(nullptr, nullptr);
  if (g_host.jobHandle) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
    jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(g_host.jobHandle, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
  }

  const std::wstring workDir = GetExeDirectory();
  const std::wstring serverBundle = workDir + L"\\dist\\server.cjs";
  std::wstring cmdLine = FileExistsW(serverBundle)
      ? L"node.exe \"" + serverBundle + L"\""
      : L"cmd.exe /c npm start";
  std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
  mutableCmd.push_back(L'\0');

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};

  const BOOL ok = CreateProcessW(
      nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
      CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP,
      nullptr, workDir.c_str(), &si, &pi);

  if (ok) {
    if (g_host.jobHandle) {
      AssignProcessToJobObject(g_host.jobHandle, pi.hProcess);
    }
    CloseHandle(pi.hThread);
    g_host.backendProcess = pi.hProcess;
  }

  // Poll local backend up to 10s; use HTTPS :3443 if local Root CA is trusted, else loopback HTTP :3000 (Secure Context)
  g_host.activeUrl = kLocalHttpFallback;
  for (int i = 0; i < 40; ++i) {
    if (ProbeLocalTcpPort(3443) && EnsureLocalTlsCertTrusted(workDir)) {
      g_host.activeUrl = kLocalHttpsUrl;
      return true;
    }
    if (ProbeLocalTcpPort(3000)) {
      g_host.activeUrl = kLocalHttpFallback;
      return true;
    }
    Sleep(250);
  }
  return ok == TRUE;
}

std::wstring ExpandEnvPathW(const wchar_t* rawPattern) {
  wchar_t expanded[MAX_PATH * 2]{};
  const DWORD len = ExpandEnvironmentStringsW(rawPattern, expanded, MAX_PATH * 2);
  if (len == 0 || len >= MAX_PATH * 2) return L"";
  return std::wstring(expanded);
}

std::wstring FindChromiumAppBrowser() {
  const wchar_t* envCandidates[] = {
      L"%ProgramFiles(x86)%\\Microsoft\\Edge\\Application\\msedge.exe",
      L"%ProgramFiles%\\Microsoft\\Edge\\Application\\msedge.exe",
      L"%LocalAppData%\\Microsoft\\Edge\\Application\\msedge.exe",
      L"%ProgramFiles%\\Google\\Chrome\\Application\\chrome.exe",
      L"%ProgramFiles(x86)%\\Google\\Chrome\\Application\\chrome.exe",
      L"%LocalAppData%\\Google\\Chrome\\Application\\chrome.exe",
  };
  for (const wchar_t* pattern : envCandidates) {
    const std::wstring resolved = ExpandEnvPathW(pattern);
    if (!resolved.empty() && FileExistsW(resolved)) {
      return resolved;
    }
  }
  return L"";
}

void LaunchGraphicalAppWindow() {
  const std::wstring profileDir = GetLocalAppDataDir() + L"\\EdgeProfile";
  SHCreateDirectoryExW(nullptr, profileDir.c_str(), nullptr);
  const std::wstring browserExe = FindChromiumAppBrowser();

  if (!browserExe.empty()) {
    const std::wstring args =
        L"--app=" + g_host.activeUrl +
        L" --user-data-dir=\"" + profileDir + L"\"" +
        L" --autoplay-policy=no-user-gesture-required";
    ShellExecuteW(nullptr, L"open", browserExe.c_str(), args.c_str(), nullptr, SW_SHOWNORMAL);
    return;
  }
  ShellExecuteW(nullptr, L"open", g_host.activeUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void InstallTrayIcon(HWND hwnd) {
  g_host.trayData.cbSize = sizeof(NOTIFYICONDATAW);
  g_host.trayData.hWnd = hwnd;
  g_host.trayData.uID = kTrayIconId;
  g_host.trayData.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  g_host.trayData.uCallbackMessage = WM_NEXUS_TRAY;
  g_host.trayData.hIcon = LoadIconW(nullptr, IDI_SHIELD);
  wcsncpy(g_host.trayData.szTip, L"Nexus Sovereign (Kore 24kHz)", 127);
  g_host.trayData.szTip[127] = L'\0';
  g_host.trayInstalled = Shell_NotifyIconW(NIM_ADD, &g_host.trayData) == TRUE;
}

void RemoveTrayIcon() {
  if (g_host.trayInstalled) {
    Shell_NotifyIconW(NIM_DELETE, &g_host.trayData);
    g_host.trayInstalled = false;
  }
}

void ShowTrayContextMenu(HWND hwnd) {
  HMENU menu = CreatePopupMenu();
  if (!menu) return;
  const bool visible = IsWindowVisible(hwnd) == TRUE;
  AppendMenuW(menu, MF_STRING, kCmdTrayOpen, L"Abrir Interfaz Nexus");
  AppendMenuW(menu, MF_STRING, kCmdTrayToggle, visible ? L"Ocultar Consola Host" : L"Mostrar Consola Host");
  AppendMenuW(menu, MF_STRING, kCmdTrayRestart, L"Reiniciar Motor Local");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kCmdTrayExit, L"Salir de Nexus");

  POINT pt{};
  GetCursorPos(&pt);
  SetForegroundWindow(hwnd);
  TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
  DestroyMenu(menu);
}

void PaintHostSurface(HWND hwnd) {
  PAINTSTRUCT ps{};
  HDC hdc = BeginPaint(hwnd, &ps);
  RECT rc{};
  GetClientRect(hwnd, &rc);
  HBRUSH bg = CreateSolidBrush(RGB(6, 10, 18));
  FillRect(hdc, &rc, bg);
  DeleteObject(bg);

  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, RGB(56, 189, 248));
  const std::wstring header = L"NEXUS SOVEREIGN — HOST NATIVO WINDOWS C++20";
  RECT rTitle{28, 28, rc.right - 28, 64};
  DrawTextW(hdc, header.c_str(), -1, &rTitle, DT_LEFT | DT_SINGLELINE);

  SetTextColor(hdc, RGB(212, 212, 216));
  const std::wstring status = L"Motor local supervisado (Job Object) · Endpoint: " + g_host.activeUrl +
      (g_host.webview2RuntimeDetected ? L" · WebView2 OK" : L" · Edge App-Mode");
  RECT rSub{28, 72, rc.right - 28, 128};
  DrawTextW(hdc, status.c_str(), -1, &rSub, DT_LEFT | DT_WORDBREAK);
  EndPaint(hwnd, &ps);
}

LRESULT CALLBACK NexusWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_PAINT:
      PaintHostSurface(hwnd);
      return 0;

    case WM_NEXUS_TRAY:
      if (LOWORD(lParam) == WM_RBUTTONUP) {
        ShowTrayContextMenu(hwnd);
      } else if (LOWORD(lParam) == WM_LBUTTONDBLCLK) {
        LaunchGraphicalAppWindow();
      }
      return 0;

    case WM_COMMAND:
      switch (LOWORD(wParam)) {
        case kCmdTrayOpen:
          LaunchGraphicalAppWindow();
          return 0;
        case kCmdTrayToggle:
          ShowWindow(hwnd, IsWindowVisible(hwnd) ? SW_HIDE : SW_SHOW);
          if (IsWindowVisible(hwnd)) SetForegroundWindow(hwnd);
          return 0;
        case kCmdTrayRestart:
          StartLocalNexusEngine();
          InvalidateRect(hwnd, nullptr, TRUE);
          LaunchGraphicalAppWindow();
          return 0;
        case kCmdTrayExit:
          g_host.exiting = true;
          DestroyWindow(hwnd);
          return 0;
      }
      break;

    case WM_CLOSE:
      if (!g_host.exiting && g_host.trayInstalled) {
        ShowWindow(hwnd, SW_HIDE);
        return 0;
      }
      DestroyWindow(hwnd);
      return 0;

    case WM_DESTROY:
      RemoveTrayIcon();
      StopLocalNexusEngine();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
  EnableDynamicPerMonitorDpi();
  const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(comHr)) return 1;

  WSADATA wsa{};
  WSAStartup(MAKEWORD(2, 2), &wsa);

  g_host.webview2RuntimeDetected = ProbeWebView2LoaderDll();
  StartLocalNexusEngine();

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = NexusWndProc;
  wc.hInstance = hInstance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  wc.lpszClassName = kWindowClassName;
  RegisterClassExW(&wc);

  HWND hwnd = CreateWindowExW(
      WS_EX_APPWINDOW,
      kWindowClassName,
      kWindowTitle,
      WS_OVERLAPPEDWINDOW,
      CW_USEDEFAULT, CW_USEDEFAULT, 720, 240,
      nullptr, nullptr, hInstance, nullptr);

  if (!hwnd) {
    StopLocalNexusEngine();
    WSACleanup();
    CoUninitialize();
    return 1;
  }

  g_host.hwnd = hwnd;
  ApplyModernDwmBackdrop(hwnd);
  InstallTrayIcon(hwnd);
  LaunchGraphicalAppWindow();

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  WSACleanup();
  CoUninitialize();
  return static_cast<int>(msg.wParam);
}
