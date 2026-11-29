#include "nsm.h"
#include <commdlg.h>
#include <shlwapi.h>

namespace {

bool g_open = false;

void FillAdapters(HWND dialog, const std::wstring& current) {
    SendDlgItemMessageW(dialog, 1014, CB_RESETCONTENT, 0, 0);
    for (const Adapter& adapter : ListAdapters()) SendDlgItemMessageW(dialog, 1014, CB_ADDSTRING, 0, (LPARAM)adapter.name.c_str());
    if (SendDlgItemMessageW(dialog, 1014, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)current.c_str()) == CB_ERR) SendDlgItemMessageW(dialog, 1014, CB_SETCURSEL, 0, 0);
}

void Step(HWND dialog, int direction) {
    LRESULT count = SendDlgItemMessageW(dialog, 1014, CB_GETCOUNT, 0, 0);
    if (count <= 0) return;
    LRESULT at = SendDlgItemMessageW(dialog, 1014, CB_GETCURSEL, 0, 0);
    SendDlgItemMessageW(dialog, 1014, CB_SETCURSEL, at == CB_ERR ? 0 : (at + direction + count) % count, 0);
}

void ShowFile(HWND dialog, const wchar_t* path) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    bool exists = GetFileAttributesExW(path, GetFileExInfoStandard, &data) != 0;
    wchar_t size[64] = L"-";
    if (exists) StrFormatByteSizeW(((LONGLONG)data.nFileSizeHigh << 32) | data.nFileSizeLow, size, 64);
    SetDlgItemTextW(dialog, 1026, size);
    SetDlgItemTextW(dialog, 1025, IsDlgButtonChecked(dialog, 1011) == BST_CHECKED ? (exists ? DatabaseStatus().c_str() : L"OK") : L"-");
}

std::wstring Selected(HWND dialog, int id) {
    LRESULT at = SendDlgItemMessageW(dialog, id, CB_GETCURSEL, 0, 0);
    if (at == CB_ERR) return L"";
    std::wstring text(SendDlgItemMessageW(dialog, id, CB_GETLBTEXTLEN, at, 0), L'\0');
    SendDlgItemMessageW(dialog, id, CB_GETLBTEXT, at, (LPARAM)&text[0]);
    return text;
}

INT_PTR CALLBACK WelcomeProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR link = LinkMessage(dialog, message, wparam, lparam);
    if (link) return link;
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    Settings& settings = AppSettings();
    switch (message) {
    case WM_INITDIALOG: {
        SetWindowTextW(dialog, L"NetSpeedMonitor");
        CenterWindow(dialog);
        SendMessageW(dialog, WM_SETICON, ICON_SMALL, (LPARAM)LoadUiIcon(100, 16));
        SendMessageW(dialog, WM_SETICON, ICON_BIG, (LPARAM)LoadUiIcon(100, 32));
        SendDlgItemMessageW(dialog, 1010, STM_SETICON, (WPARAM)LoadUiIcon(100, 32), 0);
        HFONT font = (HFONT)SendDlgItemMessageW(dialog, 1012, WM_GETFONT, 0, 0);
        LOGFONTW bold = {};
        GetObjectW(font, sizeof(bold), &bold);
        bold.lfWeight = FW_BOLD;
        SendDlgItemMessageW(dialog, 1012, WM_SETFONT, (WPARAM)CreateFontIndirectW(&bold), FALSE);
        for (int i = 0; i < 5; ++i) {
            SendDlgItemMessageW(dialog, 1018, CB_ADDSTRING, 0, (LPARAM)kLanguages[i].name);
            if (settings.Text(CoreLanguage) == kLanguages[i].code) SendDlgItemMessageW(dialog, 1018, CB_SETCURSEL, i, 0);
        }
        FillAdapters(dialog, settings.Text(CoreInterface));
        SendDlgItemMessageW(dialog, 1017, BM_SETIMAGE, IMAGE_ICON, (LPARAM)LoadUiIcon(106, 16));
        SendDlgItemMessageW(dialog, 1022, BM_SETIMAGE, IMAGE_ICON, (LPARAM)LoadUiIcon(103, 16));
        CheckDlgButton(dialog, 1011, settings.Int(TrafficEnable) ? BST_CHECKED : BST_UNCHECKED);
        SetDlgItemTextW(dialog, 1021, settings.Text(TrafficDatabase).c_str());
        ShowFile(dialog, settings.Text(TrafficDatabase).c_str());
        static const int links[] = {1029};
        PrepareLinks(dialog, links, 1);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case 1015: Step(dialog, -1); break;
        case 1016: Step(dialog, 1); break;
        case 1017: FillAdapters(dialog, Selected(dialog, 1014)); break;
        case 1011: {
            wchar_t path[MAX_PATH];
            GetDlgItemTextW(dialog, 1021, path, MAX_PATH);
            ShowFile(dialog, path);
            break;
        }
        case 1022: {
            wchar_t path[MAX_PATH];
            GetDlgItemTextW(dialog, 1021, path, MAX_PATH);
            OPENFILENAMEW open = {};
            open.lStructSize = sizeof(open);
            open.hwndOwner = dialog;
            open.lpstrFilter = L"SQLite3 (*.db)\0*.db\0";
            open.lpstrFile = path;
            open.nMaxFile = MAX_PATH;
            open.lpstrDefExt = L"db";
            open.Flags = OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
            if (GetSaveFileNameW(&open)) {
                SetDlgItemTextW(dialog, 1021, path);
                ShowFile(dialog, path);
            }
            break;
        }
        case 1029:
            if (HIWORD(wparam) == STN_CLICKED) ShowMessage(dialog, 6501, MB_OK | MB_ICONINFORMATION);
            break;
        case 1023: {
            LRESULT language = SendDlgItemMessageW(dialog, 1018, CB_GETCURSEL, 0, 0);
            if (language >= 0 && language < 5) settings.SetText(CoreLanguage, kLanguages[language].code);
            std::wstring adapter = Selected(dialog, 1014);
            if (!adapter.empty()) settings.SetText(CoreInterface, adapter);
            settings.SetInt(TrafficEnable, IsDlgButtonChecked(dialog, 1011) == BST_CHECKED ? 1 : 0);
            wchar_t path[MAX_PATH];
            GetDlgItemTextW(dialog, 1021, path, MAX_PATH);
            if (path[0]) settings.SetText(TrafficDatabase, path);
            settings.SetInt(DialogWelcome, 0);
            settings.Save();
            RefreshBand();
            EndDialog(dialog, IDOK);
            break;
        }
        case IDCANCEL:
            settings.SetInt(DialogWelcome, 0);
            settings.Save();
            EndDialog(dialog, IDCANCEL);
            break;
        }
        return TRUE;
    case WM_DESTROY: {
        HFONT font = (HFONT)SendDlgItemMessageW(dialog, 1012, WM_GETFONT, 0, 0);
        SendDlgItemMessageW(dialog, 1012, WM_SETFONT, 0, FALSE);
        if (font) DeleteObject(font);
        break;
    }
    }
    return FALSE;
}

}

void ShowWelcome(HWND owner) {
    if (g_open) return;
    const DLGTEMPLATE* tmpl = DialogTemplate(124);
    if (!tmpl) return;
    g_open = true;
    ThemeScope scope;
    DialogBoxIndirectParamW(g_module, tmpl, owner, WelcomeProc, 0);
    g_open = false;
}
