#include "nsm.h"
#include "version.h"
#include <shellapi.h>
#include <shlwapi.h>
#include <netcon.h>

namespace {

const wchar_t kCloseCheck[] = L"{783633D3-A299-4891-B8C0-96DB3E07C412}";
const GUID kConnectionManager = {0xba126ad1, 0x2166, 0x11d1, {0xb1, 0xd0, 0x00, 0x80, 0x5f, 0xc1, 0x27, 0x0e}};
const GUID kConnectionManagerIid = {0xc08956a2, 0x1cd3, 0x11d1, {0xb1, 0xc5, 0x00, 0x80, 0x5f, 0xc1, 0x27, 0x0e}};

void Explore(const wchar_t* folder) {
    ShellExecuteW(nullptr, L"open", L"explorer.exe", folder, nullptr, SW_SHOWNORMAL);
}

void SetMonitoring(bool on) {
    AppSettings().SetInt(CoreMonitoring, on ? 1 : 0);
    AppSettings().Save();
    RefreshBand();
}

void StepInterface() {
    std::vector<Adapter> adapters = ListAdapters();
    if (adapters.empty()) return;
    size_t next = 0;
    for (size_t i = 0; i < adapters.size(); ++i) {
        if (adapters[i].name == AppSettings().Text(CoreInterface)) next = (i + 1) % adapters.size();
    }
    AppSettings().SetText(CoreInterface, adapters[next].name);
    AppSettings().Save();
    RefreshBand();
}

void SwitchAdminState(const wchar_t* connection, bool enable) {
    wchar_t netsh[MAX_PATH];
    UINT length = GetSystemDirectoryW(netsh, MAX_PATH);
    if (!length || length >= MAX_PATH - 16) return;
    lstrcatW(netsh, L"\\netsh.exe");
    std::wstring arguments = std::wstring(L"interface set interface name=\"") + connection + L"\" admin=" + (enable ? L"enabled" : L"disabled");
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = netsh;
    info.lpParameters = arguments.c_str();
    info.nShow = SW_HIDE;
    ShellExecuteExW(&info);
}

void ToggleInterface() {
    std::wstring name = AppSettings().Text(CoreInterface);
    if (name.empty()) return;
    HRESULT init = CoInitialize(nullptr);
    INetConnectionManager* manager = nullptr;
    if (FAILED(CoCreateInstance(kConnectionManager, nullptr, CLSCTX_LOCAL_SERVER | CLSCTX_NO_CODE_DOWNLOAD, kConnectionManagerIid, (void**)&manager)) || !manager) {
        ThemeScope scope;
        MessageBoxW(nullptr, L"NetConnectionManager failed", L"NetSpeedMonitor", MB_OK | MB_ICONERROR);
    } else {
        IEnumNetConnection* list = nullptr;
        if (SUCCEEDED(manager->EnumConnections(NCME_DEFAULT, &list)) && list) {
            INetConnection* connection = nullptr;
            ULONG fetched = 0;
            bool found = false;
            while (!found && list->Next(1, &connection, &fetched) == S_OK && fetched == 1 && connection) {
                NETCON_PROPERTIES* props = nullptr;
                if (SUCCEEDED(connection->GetProperties(&props)) && props) {
                    if (props->pszwDeviceName && name == props->pszwDeviceName) {
                        found = true;
                        bool enable = props->Status != NCS_CONNECTED;
                        HRESULT result = enable ? connection->Connect() : connection->Disconnect();
                        if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_RETRY) && props->pszwName) SwitchAdminState(props->pszwName, enable);
                    }
                    CoTaskMemFree(props->pszwName);
                    CoTaskMemFree(props->pszwDeviceName);
                    CoTaskMemFree(props);
                }
                connection->Release();
                connection = nullptr;
            }
            list->Release();
        }
        manager->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
}

void Step(SettingId id, int count) {
    AppSettings().SetInt(id, (AppSettings().Int(id) + 1) % count);
    AppSettings().Save();
    RefreshBand();
}

INT_PTR CALLBACK InfoProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR link = LinkMessage(dialog, message, wparam, lparam);
    if (link) return link;
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    switch (message) {
    case WM_INITDIALOG: {
        SetWindowTextW(dialog, L"NetSpeedMonitor");
        CenterWindow(dialog);
        HICON icon = LoadUiIcon(100, 32);
        SendDlgItemMessageW(dialog, 4000, STM_SETICON, (WPARAM)icon, 0);
        SendMessageW(dialog, WM_SETICON, ICON_SMALL, (LPARAM)LoadUiIcon(100, 16));
        wchar_t text[128];
        wchar_t label[64] = L"Version";
        GetDlgItemTextW(dialog, 4002, label, 64);
        swprintf(text, 128, L"%ls %ls (x64)", label, NSM_VERSION_TEXT);
        SetDlgItemTextW(dialog, 4002, text);
        GetDlgItemTextW(dialog, 4005, label, 64);
        swprintf(text, 128, L"%ls %hs %hs", label, __DATE__, __TIME__);
        SetDlgItemTextW(dialog, 4005, text);
        static const int links[] = {4006, 4008};
        PrepareLinks(dialog, links, 2);
        LOGFONTW title = {};
        GetObjectW((HFONT)SendDlgItemMessageW(dialog, 4001, WM_GETFONT, 0, 0), sizeof(title), &title);
        title.lfWeight = FW_SEMIBOLD;
        SendDlgItemMessageW(dialog, 4001, WM_SETFONT, (WPARAM)CreateFontIndirectW(&title), FALSE);
        return TRUE;
    }
    case WM_DESTROY: {
        HFONT font = (HFONT)SendDlgItemMessageW(dialog, 4001, WM_GETFONT, 0, 0);
        SendDlgItemMessageW(dialog, 4001, WM_SETFONT, 0, FALSE);
        if (font) DeleteObject(font);
        break;
    }
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case 4006:
            if (HIWORD(wparam) == STN_CLICKED) OpenUrl(kDocsCom, kDocsDe);
            break;
        case 4008:
            if (HIWORD(wparam) == STN_CLICKED) OpenUrl(kWebsiteCom, kWebsiteDe);
            break;
        case 4012:
            OpenUrl(kNotesCom, kNotesDe);
            break;
        case 4013:
        case IDOK:
        case IDCANCEL:
            EndDialog(dialog, 0);
            break;
        }
        return TRUE;
    }
    return FALSE;
}

}

void ShowInfo(HWND owner) {
    static bool open = false;
    if (open) return;
    const DLGTEMPLATE* tmpl = DialogTemplate(2000);
    if (!tmpl) return;
    open = true;
    ThemeScope scope;
    DialogBoxIndirectParamW(g_module, tmpl, owner, InfoProc, 0);
    open = false;
}

void ForgetCloseQuestion() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\DontShowMeThisDialogAgain", 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    RegDeleteValueW(key, kCloseCheck);
    RegCloseKey(key);
}

void RunCommand(HWND, int command) {
    switch (command) {
    case CmdInfo: ShowInfo(nullptr); break;
    case CmdMonitoringOn: SetMonitoring(true); break;
    case CmdMonitoringOff: SetMonitoring(false); break;
    case CmdDataTraffic: ShowTraffic(nullptr); break;
    case CmdConnections: ShowConnections(nullptr); break;
    case CmdConfiguration: ShowConfiguration(nullptr); break;
    case CmdNetworkConnections: Explore(L"::{7007ACC7-3202-11D1-AAD2-00805FC1270E}"); break;
    case CmdNetworkExplorer: Explore(L"::{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}"); break;
    case CmdResetSession: ResetSession(); break;
    case CmdImport: ShowImport(nullptr); break;
    case CmdExport: ShowExport(nullptr); break;
    case CmdWebsite: OpenUrl(kWebsiteCom, kWebsiteDe); break;
    case CmdDocumentation: OpenUrl(kDocsCom, kDocsDe); break;
    case CmdClose:
        if (SHMessageBoxCheckW(nullptr, Str(6000).c_str(), L"NetSpeedMonitor", MB_YESNO | MB_ICONQUESTION, IDYES, kCloseCheck) == IDYES) CloseToolbar();
        break;
    }
}

void RunDoubleClick(HWND owner) {
    switch (AppSettings().Int(CoreDoubleClick)) {
    case 0: SetMonitoring(AppSettings().Int(CoreMonitoring) != 1); break;
    case 2: ResetSession(); break;
    case 3: RunCommand(owner, CmdConnections); break;
    case 4: RunCommand(owner, CmdConfiguration); break;
    case 5: RunCommand(owner, CmdDataTraffic); break;
    case 6: RunCommand(owner, CmdImport); break;
    case 7: RunCommand(owner, CmdExport); break;
    case 8: OpenUrl(kWebsiteCom, kWebsiteDe); break;
    case 9: OpenUrl(kNotesCom, kNotesDe); break;
    case 10: RunCommand(owner, CmdNetworkConnections); break;
    case 11: RunCommand(owner, CmdNetworkExplorer); break;
    case 12: StepInterface(); break;
    case 13: ToggleInterface(); break;
    case 14: Step(CoreBitrate, 10); break;
    case 15: Step(CorePrecision, 4); break;
    case 16: RunCommand(owner, CmdClose); break;
    }
}
