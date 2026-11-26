#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <cstdio>
#include <cwchar>

namespace {

IDeskBand2* g_band = nullptr;
HWND g_taskbar = nullptr;
HWND g_child = nullptr;
DWORD g_mode = 0;

void Place() {
    DESKBANDINFO info = {};
    info.dwMask = DBIM_MINSIZE | DBIM_ACTUAL | DBIM_MODEFLAGS;
    g_band->GetBandInfo(1, DBIF_VIEWMODE_NORMAL, &info);
    RECT client;
    GetClientRect(g_taskbar, &client);
    MoveWindow(g_child, 20, 0, info.ptMinSize.x, client.bottom, TRUE);
    wprintf(L"band %ld x %ld\n", info.ptMinSize.x, info.ptMinSize.y);
    fflush(stdout);
}

class Site : public IOleWindow, public IInputObjectSite, public IOleCommandTarget {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (riid == IID_IUnknown || riid == IID_IOleWindow) *out = static_cast<IOleWindow*>(this);
        else if (riid == IID_IInputObjectSite) *out = static_cast<IInputObjectSite*>(this);
        else if (riid == IID_IOleCommandTarget) *out = static_cast<IOleCommandTarget*>(this);
        else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetWindow(HWND* out) override {
        *out = g_taskbar;
        return S_OK;
    }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP OnFocusChangeIS(IUnknown*, BOOL) override { return S_OK; }
    STDMETHODIMP QueryStatus(const GUID*, ULONG, OLECMD*, OLECMDTEXT*) override { return E_NOTIMPL; }
    STDMETHODIMP Exec(const GUID*, DWORD, DWORD, VARIANT*, VARIANT*) override {
        if (g_child) Place();
        return S_OK;
    }
};

Site g_site;

LRESULT CALLBACK TaskbarProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_ERASEBKGND: {
        RECT rect;
        GetClientRect(hwnd, &rect);
        HBRUSH brush = CreateSolidBrush(g_mode ? RGB(240, 240, 240) : RGB(32, 32, 32));
        FillRect((HDC)wparam, &rect, brush);
        DeleteObject(brush);
        return 1;
    }
    case WM_TIMER:
        if (wparam == 1) {
            KillTimer(hwnd, 1);
            PostMessageW(g_child, WM_LBUTTONDBLCLK, 0, 0);
        } else if (wparam == 2) {
            PostQuitMessage(0);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        wprintf(L"harness <nsm.dll> <seconds> [doubleclick] [light]\n");
        return 2;
    }
    bool click = argc > 3 && wcscmp(argv[3], L"doubleclick") == 0;
    g_mode = argc > 4 && wcscmp(argv[4], L"light") == 0;
    CoInitialize(nullptr);
    HMODULE module = LoadLibraryW(argv[1]);
    if (!module) {
        wprintf(L"load failed %lu\n", GetLastError());
        return 1;
    }
    typedef HRESULT(WINAPI * GetClassObject)(REFCLSID, REFIID, void**);
    GetClassObject get = (GetClassObject)GetProcAddress(module, "DllGetClassObject");
    const CLSID clsid = {0x47adc6f3, 0xe876, 0x40bc, {0x86, 0xbd, 0xa3, 0x98, 0xe8, 0x0f, 0x5c, 0xa9}};
    IClassFactory* factory = nullptr;
    HRESULT result = get(clsid, IID_IClassFactory, (void**)&factory);
    if (FAILED(result)) {
        wprintf(L"factory failed %08lx\n", result);
        return 1;
    }
    result = factory->CreateInstance(nullptr, IID_IDeskBand2, (void**)&g_band);
    factory->Release();
    if (FAILED(result)) {
        wprintf(L"create failed %08lx\n", result);
        return 1;
    }
    WNDCLASSW cls = {};
    cls.lpfnWndProc = TaskbarProc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"HarnessTaskbar";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&cls);
    g_taskbar = CreateWindowExW(WS_EX_TOPMOST, L"HarnessTaskbar", L"Taskbar", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 0, 560, 800, 40, nullptr, nullptr, cls.hInstance, nullptr);
    IObjectWithSite* withSite = nullptr;
    g_band->QueryInterface(IID_IObjectWithSite, (void**)&withSite);
    result = withSite->SetSite(static_cast<IOleWindow*>(&g_site));
    wprintf(L"setsite %08lx\n", result);
    g_band->GetWindow(&g_child);
    Place();
    g_band->ShowDW(TRUE);
    if (click) SetTimer(g_taskbar, 1, 1500, nullptr);
    SetTimer(g_taskbar, 2, _wtoi(argv[2]) * 1000, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    withSite->SetSite(nullptr);
    withSite->Release();
    g_band->Release();
    CoUninitialize();
    wprintf(L"done\n");
    return 0;
}
