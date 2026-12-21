#include "nsm.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <comcat.h>
#include <olectl.h>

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
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ITrayDeskBand* tray = nullptr;
    HRESULT result = CoCreateInstance(CLSID_TrayDeskBand, nullptr, CLSCTX_ALL, IID_ITrayDeskBand, (void**)&tray);
    if (SUCCEEDED(result)) {
        if (status == 0) {
            AllowSetForegroundWindow(ASFW_ANY);
            result = tray->ShowDeskBand(CLSID_NetSpeedMonitor);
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
