#include "nsm.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <comcat.h>
#include <olectl.h>
#include <tlhelp32.h>

HINSTANCE g_module = nullptr;
const CLSID CLSID_NetSpeedMonitor = {0x47adc6f3, 0xe876, 0x40bc, {0x86, 0xbd, 0xa3, 0x98, 0xe8, 0x0f, 0x5c, 0xa9}};

namespace {

LONG g_locks = 0;
const wchar_t kKey[] = L"CLSID\\{47ADC6F3-E876-40BC-86BD-A398E80F5CA9}";

bool SetValue(HKEY root, const wchar_t* path, const wchar_t* name, const wchar_t* value) {
    HKEY key;
    if (RegCreateKeyExW(root, path, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) return false;
    LONG result = RegSetValueExW(key, name, 0, REG_SZ, (const BYTE*)value, (DWORD)((wcslen(value) + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

HRESULT Categories(bool add) {
    ICatRegister* reg = nullptr;
    HRESULT result = CoCreateInstance(CLSID_StdComponentCategoriesMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ICatRegister, (void**)&reg);
    if (FAILED(result)) return result;
    CATID category = CATID_DeskBand;
    result = add ? reg->RegisterClassImplCategories(CLSID_NetSpeedMonitor, 1, &category) : reg->UnRegisterClassImplCategories(CLSID_NetSpeedMonitor, 1, &category);
    reg->Release();
    return result;
}

bool InTaskbar() {
    HWND bar = FindWindowExW(FindWindowW(L"Shell_TrayWnd", nullptr), nullptr, L"ReBarWindow32", nullptr);
    return bar && FindWindowExW(bar, nullptr, L"NetSpeedMonitorBand", nullptr);
}

bool LoadedIn(DWORD pid) {
    HANDLE modules = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    if (modules == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W module = {};
    module.dwSize = sizeof(module);
    bool found = false;
    for (BOOL more = Module32FirstW(modules, &module); more && !found; more = Module32NextW(modules, &module)) found = !lstrcmpiW(module.szModule, L"nsm.dll");
    CloseHandle(modules);
    return found;
}

// Valuable-Run-Lesson: Explorer can hang for minutes when asked to close, even without this toolbar, yet it saves the taskbar first; ended without being asked, it forgets a toolbar added since sign-in.
bool ReloadTaskbar() {
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    DWORD pid = 0;
    GetWindowThreadProcessId(tray, &pid);
    if (!pid || !LoadedIn(pid)) return false;
    HANDLE explorer = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
    if (!explorer) return false;
    PostMessageW(tray, WM_USER + 436, 0, 0);
    bool closed = WaitForSingleObject(explorer, 2000) == WAIT_OBJECT_0;
    if (!closed) TerminateProcess(explorer, (UINT)-1);
    CloseHandle(explorer);
    for (int i = 0; i < 100 && !InTaskbar(); ++i) {
        if (i == (closed ? 0 : 30) && !FindWindowW(L"Shell_TrayWnd", nullptr)) {
            wchar_t windows[MAX_PATH];
            GetWindowsDirectoryW(windows, MAX_PATH);
            ShellExecuteW(nullptr, L"open", (std::wstring(windows) + L"\\explorer.exe").c_str(), nullptr, windows, SW_SHOWNORMAL);
        }
        Sleep(100);
    }
    return InTaskbar();
}

}

HRESULT GetBandFactory(REFIID riid, void** out);

void ModuleLock() {
    InterlockedIncrement(&g_locks);
}

void ModuleUnlock() {
    InterlockedDecrement(&g_locks);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

STDAPI DllCanUnloadNow() {
    return g_locks == 0 ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (clsid != CLSID_NetSpeedMonitor) return CLASS_E_CLASSNOTAVAILABLE;
    return GetBandFactory(riid, out);
}

STDAPI DllRegisterServer() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_module, path, MAX_PATH);
    std::wstring server = std::wstring(kKey) + L"\\InprocServer32";
    if (!SetValue(HKEY_CLASSES_ROOT, kKey, nullptr, L"NetSpeedMonitor")) return SELFREG_E_CLASS;
    if (!SetValue(HKEY_CLASSES_ROOT, server.c_str(), nullptr, path)) return SELFREG_E_CLASS;
    if (!SetValue(HKEY_CLASSES_ROOT, server.c_str(), L"ThreadingModel", L"Apartment")) return SELFREG_E_CLASS;
    CoInitialize(nullptr);
    HRESULT result = Categories(true);
    CoUninitialize();
    return result;
}

STDAPI DllUnregisterServer() {
    CoInitialize(nullptr);
    Categories(false);
    CoUninitialize();
    RegDeleteTreeW(HKEY_CLASSES_ROOT, kKey);
    return S_OK;
}

STDAPI DllSetToolbarStatus(int status) {
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    bool newTaskbar = taskbar && FindWindowExW(taskbar, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
    if (newTaskbar) {
        if (status == 0) return ShowTaskbarHost();
        if (status == 1) return HideTaskbarHost();
        if (status == 2) return RefreshTaskbarHost();
    }
    if (status == 1) HideTaskbarHost();
    if (status == 0 && ReloadTaskbar()) return S_OK;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ITrayDeskBand* tray = nullptr;
    HRESULT result = CoCreateInstance(CLSID_TrayDeskBand, nullptr, CLSCTX_ALL, IID_ITrayDeskBand, (void**)&tray);
    if (SUCCEEDED(result)) {
        if (status == 0) {
            AllowSetForegroundWindow(ASFW_ANY);
            // Valuable-Run-Lesson: Explorer refuses the first request for a toolbar it has never seen and accepts the same request a moment later.
            for (int i = 0; i < 20 && FAILED(result = tray->ShowDeskBand(CLSID_NetSpeedMonitor)); ++i) Sleep(250);
        } else if (status == 1) {
            result = tray->HideDeskBand(CLSID_NetSpeedMonitor);
        } else {
            result = tray->DeskBandRegistrationChanged();
        }
        tray->Release();
    }
    CoUninitialize();
    return result;
}
