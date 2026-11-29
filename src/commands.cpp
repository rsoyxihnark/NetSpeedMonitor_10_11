#include "nsm.h"
#include "version.h"
#include <shellapi.h>
#include <shlwapi.h>

namespace {

const wchar_t kCloseCheck[] = L"{783633D3-A299-4891-B8C0-96DB3E07C412}";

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
        return TRUE;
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
    case 14: Step(CoreBitrate, 10); break;
    case 15: Step(CorePrecision, 4); break;
    case 16: RunCommand(owner, CmdClose); break;
    }
}
