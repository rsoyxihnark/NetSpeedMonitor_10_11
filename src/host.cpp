#include "nsm.h"
#include <shellapi.h>

namespace {

const wchar_t kHostClass[] = L"NetSpeedMonitorHost";
const wchar_t kMutex[] = L"Local\\NetSpeedMonitorTaskbarHost";
const wchar_t kReady[] = L"Local\\NetSpeedMonitorTaskbarHostReady";
const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t kRunValue[] = L"NetSpeedMonitor";
const UINT_PTR kMaintainTimer = 1;
const UINT kMsgLayout = WM_APP + 101;
const UINT kMsgRefresh = WM_APP + 102;

HWND g_control = nullptr;
HANDLE g_mutex = nullptr;
HANDLE g_ready = nullptr;
bool g_readySignaled = false;
UINT g_taskbarCreated = 0;

bool HostExePath(std::wstring& path) {
    wchar_t buffer[MAX_PATH];
    DWORD length = GetModuleFileNameW(g_module, buffer, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    wchar_t* slash = wcsrchr(buffer, L'\\');
    if (!slash) return false;
    size_t room = MAX_PATH - (size_t)(slash + 1 - buffer);
    if (room < 10) return false;
    lstrcpynW(slash + 1, L"nsmbar.exe", (int)room);
    path = buffer;
    return true;
}

bool SetHostStartup(bool enable) {
    if (enable) {
        std::wstring exe;
        if (!HostExePath(exe)) return false;
        std::wstring command = L"\"" + exe + L"\"";
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return false;
        LONG result = RegSetValueExW(key, kRunValue, 0, REG_SZ, (const BYTE*)command.c_str(), (DWORD)((command.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
        return result == ERROR_SUCCESS;
    }
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return true;
    LONG result = RegDeleteValueW(key, kRunValue);
    RegCloseKey(key);
    return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
}

bool HostRunning() {
    HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, kMutex);
    if (!mutex) return false;
    CloseHandle(mutex);
    return true;
}

bool AttachBand(HWND band, HWND taskbar) {
    ShowWindow(band, SW_HIDE);
    LONG_PTR style = GetWindowLongPtrW(band, GWL_STYLE);
    style = (style & ~WS_POPUP) | WS_CHILD | WS_CLIPSIBLINGS;
    SetWindowLongPtrW(band, GWL_STYLE, style);
    SetParent(band, taskbar);
    if (GetParent(band) != taskbar) return false;
    SetWindowPos(band, nullptr, 0, 0, 10, 10, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    return true;
}

void Reposition(HWND taskbar, HWND band, bool force) {
    SIZE size = MeasureTaskbarBand();
    int width = size.cx > 0 ? (int)size.cx : 1;
    int height = size.cy > 0 ? (int)size.cy : 1;
    RECT taskbarRect;
    if (!GetWindowRect(taskbar, &taskbarRect)) return;
    RECT client = taskbarRect;
    MapWindowPoints(HWND_DESKTOP, taskbar, (POINT*)&client, 2);
    int barWidth = client.right - client.left;
    int barHeight = client.bottom - client.top;
    if (barWidth <= 0 || barHeight <= 0) return;
    UINT dpi = 96;
    HMODULE user = GetModuleHandleW(L"user32.dll");
    typedef UINT(WINAPI * GetDpiForWindowFn)(HWND);
    GetDpiForWindowFn getDpi = user ? (GetDpiForWindowFn)(void*)GetProcAddress(user, "GetDpiForWindow") : nullptr;
    if (getDpi) dpi = getDpi(taskbar);
    if (!dpi) dpi = 96;
    int gap = MulDiv(4, (int)dpi, 96);
    int rightEdge = 0;
    bool anchored = false;
    HWND tray = FindWindowExW(taskbar, nullptr, L"TrayNotifyWnd", nullptr);
    if (tray) {
        RECT rect;
        if (GetWindowRect(tray, &rect)) {
            MapWindowPoints(HWND_DESKTOP, taskbar, (POINT*)&rect, 2);
            if (rect.right > rect.left && rect.left >= client.left && rect.left < client.right) {
                rightEdge = rect.left;
                anchored = true;
            }
        }
    }
    if (!anchored) rightEdge = client.right - MulDiv(88, (int)dpi, 96);
    int x = rightEdge - gap - width;
    HWND rebar = FindWindowExW(taskbar, nullptr, L"ReBarWindow32", nullptr);
    if (rebar && IsWindowVisible(rebar)) {
        RECT rect;
        if (GetWindowRect(rebar, &rect)) {
            MapWindowPoints(HWND_DESKTOP, taskbar, (POINT*)&rect, 2);
            if (rect.right > rect.left && rect.right <= rightEdge && x < rect.right + gap) {
                int alternate = rect.right + gap;
                if (alternate + width <= rightEdge - gap) x = alternate;
                else {
                    int left = rect.left - gap - width;
                    if (left >= client.left + gap) x = left;
                }
            }
        }
    }
    if (x + width > client.right - gap) x = client.right - gap - width;
    if (x < client.left + gap) x = client.left + gap;
    if (x + width > client.right) x = client.right - width;
    if (x < client.left) x = client.left;
    int y = client.top + (barHeight - height) / 2;
    if (y < client.top) y = client.top;
    if (y + height > client.bottom) y = client.bottom - height;
    static HWND lastBand = nullptr;
    static RECT lastRect = {};
    static bool haveLast = false;
    RECT target = {x, y, x + width, y + height};
    if (!force && haveLast && lastBand == band && EqualRect(&lastRect, &target)) return;
    if (SetWindowPos(band, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW)) {
        lastBand = band;
        lastRect = target;
        haveLast = true;
        InvalidateRect(band, nullptr, FALSE);
    }
}

void Maintain(bool force) {
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!taskbar) {
        DestroyTaskbarBand();
        return;
    }
    HWND band = TaskbarBandWindow();
    if (band && !IsWindow(band)) {
        DestroyTaskbarBand();
        band = nullptr;
    }
    if (!band) {
        band = CreateTaskbarBand();
        if (!band) return;
        force = true;
    }
    if (GetParent(band) != taskbar) {
        if (!AttachBand(band, taskbar)) return;
        force = true;
    }
    if (GetWindow(taskbar, GW_CHILD) != band) SetWindowPos(band, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Reposition(taskbar, band, force);
    if (!g_readySignaled && g_ready) {
        SetEvent(g_ready);
        g_readySignaled = true;
    }
}

LRESULT CALLBACK HostProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == g_taskbarCreated) {
        Maintain(true);
        return 0;
    }
    switch (message) {
    case WM_TIMER:
        if (wparam == kMaintainTimer) Maintain(false);
        return 0;
    case kMsgLayout:
        Maintain(false);
        return 0;
    case kMsgRefresh:
        Maintain(true);
        if (HWND band = TaskbarBandWindow()) InvalidateRect(band, nullptr, FALSE);
        return 0;
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        if (HWND band = TaskbarBandWindow()) InvalidateRect(band, nullptr, FALSE);
        Maintain(false);
        return 0;
    case WM_CLOSE:
        DestroyTaskbarBand();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_control = nullptr;
        PostQuitMessage(0);
        return 0;
    case WM_QUERYENDSESSION:
        return TRUE;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

}

void NotifyTaskbarHost() {
    if (g_control) PostMessageW(g_control, kMsgLayout, 0, 0);
}

void CloseTaskbarHost() {
    SetHostStartup(false);
    if (g_control) PostMessageW(g_control, WM_CLOSE, 0, 0);
}

HWND TaskbarMenuOwner() {
    return g_control;
}

HRESULT ShowTaskbarHost() {
    if (!SetHostStartup(true)) return E_FAIL;
    if (HostRunning()) {
        HWND control = FindWindowW(kHostClass, nullptr);
        if (control) PostMessageW(control, kMsgRefresh, 0, 0);
        return S_OK;
    }
    std::wstring exe;
    if (!HostExePath(exe)) return E_FAIL;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, kReady);
    if (ready) ResetEvent(ready);
    std::wstring command = L"\"" + exe + L"\"";
    std::wstring folder = exe;
    size_t slash = folder.find_last_of(L'\\');
    if (slash != std::wstring::npos) folder.resize(slash);
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    BOOL created = CreateProcessW(exe.c_str(), &mutableCommand[0], nullptr, nullptr, FALSE, 0, nullptr, folder.empty() ? nullptr : folder.c_str(), &startup, &process);
    if (!created) {
        if (ready) CloseHandle(ready);
        return E_FAIL;
    }
    DWORD wait = ready ? WaitForSingleObject(ready, 5000) : WaitForSingleObject(process.hProcess, 300);
    bool ok = ready ? wait == WAIT_OBJECT_0 : wait == WAIT_TIMEOUT;
    if (ready) CloseHandle(ready);
    if (!ok) {
        if (WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT) TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, 2000);
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return ok ? S_OK : E_FAIL;
}

HRESULT HideTaskbarHost() {
    SetHostStartup(false);
    HWND control = FindWindowW(kHostClass, nullptr);
    if (!control) return S_OK;
    DWORD pid = 0;
    GetWindowThreadProcessId(control, &pid);
    HANDLE process = pid ? OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid) : nullptr;
    PostMessageW(control, WM_CLOSE, 0, 0);
    if (process) {
        bool exited = WaitForSingleObject(process, 5000) == WAIT_OBJECT_0;
        if (!exited) {
            TerminateProcess(process, 0);
            exited = WaitForSingleObject(process, 2000) == WAIT_OBJECT_0;
        }
        CloseHandle(process);
        if (exited) return S_OK;
    }
    for (int i = 0; i < 100 && IsWindow(control); ++i) Sleep(50);
    return IsWindow(control) ? E_FAIL : S_OK;
}

HRESULT RefreshTaskbarHost() {
    HWND control = FindWindowW(kHostClass, nullptr);
    if (control) PostMessageW(control, kMsgRefresh, 0, 0);
    return S_OK;
}

extern "C" int WINAPI DllRunTaskbarHost(HINSTANCE) {
    g_mutex = CreateMutexW(nullptr, FALSE, kMutex);
    if (g_mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(g_mutex);
        g_mutex = nullptr;
        return 0;
    }
    g_ready = CreateEventW(nullptr, TRUE, FALSE, kReady);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    InitControls();
    AppSettings().Load();
    WNDCLASSW cls = {};
    cls.lpfnWndProc = HostProc;
    cls.hInstance = g_module;
    cls.lpszClassName = kHostClass;
    RegisterClassW(&cls);
    g_control = CreateWindowExW(WS_EX_TOOLWINDOW, kHostClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, g_module, nullptr);
    int result = 1;
    if (g_control) {
        SetTimer(g_control, kMaintainTimer, 250, nullptr);
        Maintain(true);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        result = 0;
    }
    DestroyTaskbarBand();
    if (g_control) DestroyWindow(g_control);
    g_control = nullptr;
    if (g_ready) {
        CloseHandle(g_ready);
        g_ready = nullptr;
    }
    if (g_mutex) {
        CloseHandle(g_mutex);
        g_mutex = nullptr;
    }
    if (com) CoUninitialize();
    return result;
}
