#include "nsm.h"
#include <commctrl.h>
#include <commdlg.h>
#include <uxtheme.h>
#include <shlwapi.h>
#include <cstdio>

INT_PTR ShowPropertySheet(PROPSHEETHEADERW* header);

const Language kLanguages[5] = {
    {L"en-us", L"English"},
    {L"de-de", L"Deutsch"},
    {L"it-it", L"Italiano"},
    {L"ru-ru", L"\x0420\x0443\x0441\x0441\x043a\x0438\x0439"},
    {L"es-es", L"Espa\x00f1ol"},
};

namespace {

const int kDelays[] = {0, 100, 250, 500, 750, 1000, 1500, 2000, 3000, 5000};
const wchar_t* const kPrecisionSamples[4] = {L"12", L"12.3", L"12.34", L"12.345"};

const UINT kReload = WM_APP + 20;
const int kDatabaseLinks[] = {4309, 4310, 4311, 4312, 4313};
const int kTooltipLinks[] = {4404, 4405};
HWND g_sheet = nullptr;
SIZE g_pageSize = {0, 0};
bool g_loading = false;
COLORREF g_color = 0;
COLORREF g_custom[16];

void Clear(HWND dialog, int id) {
    SendDlgItemMessageW(dialog, id, CB_RESETCONTENT, 0, 0);
}

void Changed(HWND page) {
    PropSheet_Changed(GetParent(page), page);
}

void AddItem(HWND dialog, int id, const std::wstring& text, LPARAM data) {
    LRESULT at = SendDlgItemMessageW(dialog, id, CB_ADDSTRING, 0, (LPARAM)text.c_str());
    SendDlgItemMessageW(dialog, id, CB_SETITEMDATA, at, data);
}

void SelectData(HWND dialog, int id, LPARAM data) {
    LRESULT count = SendDlgItemMessageW(dialog, id, CB_GETCOUNT, 0, 0);
    for (LRESULT i = 0; i < count; ++i) {
        if (SendDlgItemMessageW(dialog, id, CB_GETITEMDATA, i, 0) == data) {
            SendDlgItemMessageW(dialog, id, CB_SETCURSEL, i, 0);
            return;
        }
    }
}

LPARAM SelectedData(HWND dialog, int id, LPARAM fallback) {
    LRESULT at = SendDlgItemMessageW(dialog, id, CB_GETCURSEL, 0, 0);
    return at == CB_ERR ? fallback : SendDlgItemMessageW(dialog, id, CB_GETITEMDATA, at, 0);
}

std::wstring SelectedText(HWND dialog, int id) {
    LRESULT at = SendDlgItemMessageW(dialog, id, CB_GETCURSEL, 0, 0);
    if (at == CB_ERR) return L"";
    std::wstring text(SendDlgItemMessageW(dialog, id, CB_GETLBTEXTLEN, at, 0), L'\0');
    SendDlgItemMessageW(dialog, id, CB_GETLBTEXT, at, (LPARAM)&text[0]);
    return text;
}

void SetIconButton(HWND dialog, int id, UINT icon) {
    SetButtonIcon(dialog, id, icon);
}

bool Checked(HWND dialog, int id) {
    return IsDlgButtonChecked(dialog, id) == BST_CHECKED;
}

void Check(HWND dialog, int id, bool on) {
    CheckDlgButton(dialog, id, on ? BST_CHECKED : BST_UNCHECKED);
}

bool Applied(UINT message, LPARAM lparam) {
    return message == WM_NOTIFY && ((NMHDR*)lparam)->code == PSN_APPLY;
}

INT_PTR Commit() {
    AppSettings().Save();
    RefreshBand();
    return TRUE;
}

void FillAdapters(HWND dialog, const std::wstring& current) {
    SendDlgItemMessageW(dialog, 4101, CB_RESETCONTENT, 0, 0);
    for (const Adapter& adapter : ListAdapters()) SendDlgItemMessageW(dialog, 4101, CB_ADDSTRING, 0, (LPARAM)adapter.name.c_str());
    LRESULT at = SendDlgItemMessageW(dialog, 4101, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)current.c_str());
    SendDlgItemMessageW(dialog, 4101, CB_SETCURSEL, at == CB_ERR ? 0 : at, 0);
}

void StepAdapter(HWND dialog, int direction) {
    LRESULT count = SendDlgItemMessageW(dialog, 4101, CB_GETCOUNT, 0, 0);
    if (count <= 0) return;
    LRESULT at = SendDlgItemMessageW(dialog, 4101, CB_GETCURSEL, 0, 0);
    at = at == CB_ERR ? 0 : (at + direction + count) % count;
    SendDlgItemMessageW(dialog, 4101, CB_SETCURSEL, at, 0);
}

INT_PTR CALLBACK GeneralProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    Settings& settings = AppSettings();
    switch (message) {
    case WM_INITDIALOG:
        SetIconButton(dialog, 4104, 106);
        SetIconButton(dialog, 4113, 101);
        [[fallthrough]];
    case kReload:
        FillAdapters(dialog, settings.Text(CoreInterface));
        Clear(dialog, 4106);
        for (int i = 0; i < 10; ++i) AddItem(dialog, 4106, kUnits[i].name, i);
        SelectData(dialog, 4106, settings.Int(CoreBitrate));
        Clear(dialog, 4108);
        for (int i = 0; i < 4; ++i) AddItem(dialog, 4108, kPrecisionSamples[i], i);
        SelectData(dialog, 4108, settings.Int(CorePrecision));
        Check(dialog, 4109, settings.Int(CoreMonitoring) == 1);
        Clear(dialog, 4112);
        for (int i = 0; i < 5; ++i) AddItem(dialog, 4112, kLanguages[i].name, i);
        for (int i = 0; i < 5; ++i) {
            if (settings.Text(CoreLanguage) == kLanguages[i].code) SelectData(dialog, 4112, i);
        }
        Clear(dialog, 4115);
        for (int i = 0; i < 17; ++i) {
            if (i != 1) AddItem(dialog, 4115, Str(6301 + i), i);
        }
        SelectData(dialog, 4115, settings.Int(CoreDoubleClick));
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case 4102: StepAdapter(dialog, -1); Changed(dialog); break;
        case 4103: StepAdapter(dialog, 1); Changed(dialog); break;
        case 4104: FillAdapters(dialog, SelectedText(dialog, 4101)); break;
        case 4113: ShowMessage(dialog, 6330, MB_OK | MB_ICONINFORMATION); break;
        case 4109: Changed(dialog); break;
        default:
            if (HIWORD(wparam) == CBN_SELCHANGE) Changed(dialog);
        }
        return TRUE;
    default:
        if (Applied(message, lparam)) {
            std::wstring adapter = SelectedText(dialog, 4101);
            if (!adapter.empty()) settings.SetText(CoreInterface, adapter);
            settings.SetInt(CoreBitrate, (int)SelectedData(dialog, 4106, settings.Int(CoreBitrate)));
            settings.SetInt(CorePrecision, (int)SelectedData(dialog, 4108, settings.Int(CorePrecision)));
            settings.SetInt(CoreMonitoring, Checked(dialog, 4109) ? 1 : 0);
            LPARAM language = SelectedData(dialog, 4112, -1);
            if (language >= 0) settings.SetText(CoreLanguage, kLanguages[language].code);
            settings.SetInt(CoreDoubleClick, (int)SelectedData(dialog, 4115, settings.Int(CoreDoubleClick)));
            return Commit();
        }
    }
    return FALSE;
}

int CALLBACK AddFont(const LOGFONTW* font, const TEXTMETRICW*, DWORD, LPARAM combo) {
    if (font->lfFaceName[0] == L'@') return 1;
    if (SendMessageW((HWND)combo, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)font->lfFaceName) == CB_ERR) SendMessageW((HWND)combo, CB_ADDSTRING, 0, (LPARAM)font->lfFaceName);
    return 1;
}

INT_PTR CALLBACK LayoutProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    Settings& settings = AppSettings();
    switch (message) {
    case WM_INITDIALOG:
        SendDlgItemMessageW(dialog, 4220, EM_LIMITTEXT, 16, 0);
        SendDlgItemMessageW(dialog, 4222, EM_LIMITTEXT, 16, 0);
        SetWindowLongPtrW(GetDlgItem(dialog, 4204), GWL_STYLE, GetWindowLongPtrW(GetDlgItem(dialog, 4204), GWL_STYLE) | SS_NOTIFY);
        [[fallthrough]];
    case kReload: {
        g_loading = true;
        if (!SendDlgItemMessageW(dialog, 4201, CB_GETCOUNT, 0, 0)) {
            HDC dc = GetDC(dialog);
            LOGFONTW query = {};
            query.lfCharSet = DEFAULT_CHARSET;
            EnumFontFamiliesExW(dc, &query, AddFont, (LPARAM)GetDlgItem(dialog, 4201), 0);
            ReleaseDC(dialog, dc);
        }
        if (SendDlgItemMessageW(dialog, 4201, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)settings.Text(LayoutFont).c_str()) == CB_ERR) SendDlgItemMessageW(dialog, 4201, CB_ADDSTRING, 0, (LPARAM)settings.Text(LayoutFont).c_str());
        SendDlgItemMessageW(dialog, 4201, CB_SETCURSEL, SendDlgItemMessageW(dialog, 4201, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)settings.Text(LayoutFont).c_str()), 0);
        Clear(dialog, 4202);
        for (int size = 6; size <= 30; ++size) AddItem(dialog, 4202, std::to_wstring(size), size);
        SelectData(dialog, 4202, settings.Int(LayoutSize));
        Clear(dialog, 4203);
        for (int i = 0; i < 4; ++i) AddItem(dialog, 4203, Str(6401 + i), i);
        SelectData(dialog, 4203, settings.Int(LayoutQuality));
        g_color = (COLORREF)settings.Int(LayoutColor);
        InvalidateRect(GetDlgItem(dialog, 4204), nullptr, TRUE);
        Clear(dialog, 4206);
        for (int glow = 0; glow <= 50; ++glow) AddItem(dialog, 4206, std::to_wstring(glow), glow);
        SelectData(dialog, 4206, settings.Int(LayoutGlow));
        EnableWindow(GetDlgItem(dialog, 4206), IsThemeActive());
        EnableWindow(GetDlgItem(dialog, 4205), IsThemeActive());
        Check(dialog, 4207, settings.Int(LayoutBold) == 1);
        Clear(dialog, 4210);
        for (int i = 0; i < 3; ++i) AddItem(dialog, 4210, Str(6405 + i), i);
        SelectData(dialog, 4210, settings.Int(LayoutPosHor));
        Clear(dialog, 4212);
        for (int i = 0; i < 3; ++i) AddItem(dialog, 4212, Str(6408 + i), i);
        SelectData(dialog, 4212, settings.Int(LayoutPosVer));
        Clear(dialog, 4214);
        for (int width = 4; width <= 10; ++width) AddItem(dialog, 4214, std::to_wstring(width), width);
        SelectData(dialog, 4214, settings.Int(LayoutValueWidth));
        Check(dialog, 4216, settings.Int(LayoutBitrate) == 1);
        Check(dialog, 4217, settings.Int(LayoutChangeOrder) == 0);
        Check(dialog, 4218, settings.Int(LayoutAlignment) == 1);
        SetDlgItemTextW(dialog, 4220, settings.Text(LayoutTextRecv).c_str());
        SetDlgItemTextW(dialog, 4222, settings.Text(LayoutTextSent).c_str());
        g_loading = false;
        return TRUE;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* item = (DRAWITEMSTRUCT*)lparam;
        if (item->CtlID != 4204) return FALSE;
        HBRUSH brush = CreateSolidBrush(g_color);
        FillRect(item->hDC, &item->rcItem, brush);
        DeleteObject(brush);
        FrameRect(item->hDC, &item->rcItem, GetSysColorBrush(COLOR_WINDOWFRAME));
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wparam) == 4204 && HIWORD(wparam) == STN_CLICKED) {
            CHOOSECOLORW choose = {};
            choose.lStructSize = sizeof(choose);
            choose.hwndOwner = dialog;
            choose.rgbResult = g_color;
            choose.lpCustColors = g_custom;
            choose.Flags = CC_RGBINIT | CC_FULLOPEN;
            if (ChooseColorW(&choose)) {
                g_color = choose.rgbResult;
                InvalidateRect(GetDlgItem(dialog, 4204), nullptr, TRUE);
                Changed(dialog);
            }
        } else if (!g_loading && (HIWORD(wparam) == CBN_SELCHANGE || HIWORD(wparam) == BN_CLICKED || HIWORD(wparam) == EN_CHANGE)) {
            Changed(dialog);
        }
        return TRUE;
    default:
        if (Applied(message, lparam)) {
            std::wstring font = SelectedText(dialog, 4201);
            if (!font.empty()) settings.SetText(LayoutFont, font);
            settings.SetInt(LayoutSize, (int)SelectedData(dialog, 4202, settings.Int(LayoutSize)));
            settings.SetInt(LayoutQuality, (int)SelectedData(dialog, 4203, settings.Int(LayoutQuality)));
            settings.SetInt(LayoutColor, (int)g_color);
            settings.SetInt(LayoutGlow, (int)SelectedData(dialog, 4206, settings.Int(LayoutGlow)));
            settings.SetInt(LayoutBold, Checked(dialog, 4207) ? 1 : 0);
            settings.SetInt(LayoutPosHor, (int)SelectedData(dialog, 4210, settings.Int(LayoutPosHor)));
            settings.SetInt(LayoutPosVer, (int)SelectedData(dialog, 4212, settings.Int(LayoutPosVer)));
            settings.SetInt(LayoutValueWidth, (int)SelectedData(dialog, 4214, settings.Int(LayoutValueWidth)));
            settings.SetInt(LayoutBitrate, Checked(dialog, 4216) ? 1 : 0);
            settings.SetInt(LayoutChangeOrder, Checked(dialog, 4217) ? 0 : 1);
            settings.SetInt(LayoutAlignment, Checked(dialog, 4218) ? 1 : 0);
            wchar_t text[32];
            GetDlgItemTextW(dialog, 4220, text, 32);
            settings.SetText(LayoutTextRecv, text);
            GetDlgItemTextW(dialog, 4222, text, 32);
            settings.SetText(LayoutTextSent, text);
            return Commit();
        }
    }
    return FALSE;
}

void ShowDatabaseStatus(HWND dialog, const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        wchar_t size[64];
        StrFormatByteSizeW(((LONGLONG)data.nFileSizeHigh << 32) | data.nFileSizeLow, size, 64);
        SetDlgItemTextW(dialog, 4308, size);
    } else {
        SetDlgItemTextW(dialog, 4308, L"-");
    }
}

INT_PTR CALLBACK DatabaseProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR link = LinkMessage(dialog, message, wparam, lparam);
    if (link) return link;
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    Settings& settings = AppSettings();
    switch (message) {
    case WM_INITDIALOG:
        SetIconButton(dialog, 4304, 103);
        PrepareLinks(dialog, kDatabaseLinks, 5);
        [[fallthrough]];
    case kReload:
        Check(dialog, 4301, settings.Int(TrafficEnable) == 1);
        SetDlgItemTextW(dialog, 4303, settings.Text(TrafficDatabase).c_str());
        ShowDatabaseStatus(dialog, settings.Text(TrafficDatabase));
        SetDlgItemTextW(dialog, 4306, DatabaseStatus().c_str());
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case 4301: Changed(dialog); break;
        case 4304: {
            wchar_t path[MAX_PATH];
            GetDlgItemTextW(dialog, 4303, path, MAX_PATH);
            OPENFILENAMEW open = {};
            open.lStructSize = sizeof(open);
            open.hwndOwner = dialog;
            open.lpstrFilter = L"SQLite3 (*.db)\0*.db\0";
            open.lpstrFile = path;
            open.nMaxFile = MAX_PATH;
            open.lpstrDefExt = L"db";
            open.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
            if (GetSaveFileNameW(&open)) {
                SetDlgItemTextW(dialog, 4303, path);
                ShowDatabaseStatus(dialog, path);
                Changed(dialog);
            }
            break;
        }
        case 4309:
            if (HIWORD(wparam) == STN_CLICKED) ShowImport(dialog);
            break;
        case 4310:
            if (HIWORD(wparam) == STN_CLICKED) ShowExport(dialog);
            break;
        case 4311:
            if (HIWORD(wparam) == STN_CLICKED && ClearDatabase(dialog)) ShowDatabaseStatus(dialog, AppSettings().Text(TrafficDatabase));
            break;
        case 4312:
            if (HIWORD(wparam) == STN_CLICKED) ResetSession();
            break;
        case 4313:
            if (HIWORD(wparam) == STN_CLICKED) ShowMessage(dialog, 6501, MB_OK | MB_ICONINFORMATION);
            break;
        }
        return TRUE;
    default:
        if (Applied(message, lparam)) {
            settings.SetInt(TrafficEnable, Checked(dialog, 4301) ? 1 : 0);
            wchar_t path[MAX_PATH];
            GetDlgItemTextW(dialog, 4303, path, MAX_PATH);
            if (path[0]) settings.SetText(TrafficDatabase, path);
            return Commit();
        }
    }
    return FALSE;
}

INT_PTR CALLBACK TooltipProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR link = LinkMessage(dialog, message, wparam, lparam);
    if (link) return link;
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    Settings& settings = AppSettings();
    switch (message) {
    case WM_INITDIALOG:
        PrepareLinks(dialog, kTooltipLinks, 2);
        [[fallthrough]];
    case kReload: {
        Check(dialog, 4401, settings.Int(TooltipEnable) == 1);
        Clear(dialog, 4403);
        bool found = false;
        for (int delay : kDelays) {
            AddItem(dialog, 4403, std::to_wstring(delay), delay);
            found |= delay == settings.Int(TooltipDelay);
        }
        if (!found) AddItem(dialog, 4403, std::to_wstring(settings.Int(TooltipDelay)), settings.Int(TooltipDelay));
        SelectData(dialog, 4403, settings.Int(TooltipDelay));
        Clear(dialog, 4407);
        AddItem(dialog, 4407, L"MB", 0);
        AddItem(dialog, 4407, L"GB", 1);
        SelectData(dialog, 4407, settings.Int(TooltipUnit));
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case 4404:
            if (HIWORD(wparam) == STN_CLICKED) ShowMessage(dialog, 6602, MB_OK | MB_ICONINFORMATION);
            break;
        case 4405:
            if (HIWORD(wparam) == STN_CLICKED) ShowMessage(dialog, 6601, MB_OK | MB_ICONINFORMATION);
            break;
        default:
            if (HIWORD(wparam) == CBN_SELCHANGE || HIWORD(wparam) == BN_CLICKED) Changed(dialog);
        }
        return TRUE;
    default:
        if (Applied(message, lparam)) {
            settings.SetInt(TooltipEnable, Checked(dialog, 4401) ? 1 : 0);
            settings.SetInt(TooltipDelay, (int)SelectedData(dialog, 4403, settings.Int(TooltipDelay)));
            settings.SetInt(TooltipUnit, (int)SelectedData(dialog, 4407, settings.Int(TooltipUnit)));
            return Commit();
        }
    }
    return FALSE;
}

INT_PTR CALLBACK AdvancedProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    switch (message) {
    case WM_INITDIALOG:
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wparam) == 4502 && ShowMessage(dialog, 6010, MB_YESNO | MB_ICONQUESTION) == IDYES) {
            AppSettings().Reset();
            AppSettings().Save();
            ForgetCloseQuestion();
            RefreshBand();
            ShowMessage(dialog, 6011, MB_OK | MB_ICONINFORMATION);
            HWND sheet = GetParent(dialog);
            for (int i = 0; i < 5; ++i) {
                HWND page = PropSheet_IndexToHwnd(sheet, i);
                if (!page) continue;
                SendMessageW(page, kReload, 0, 0);
                PropSheet_Changed(sheet, page);
            }
            PostMessageW(sheet, PSM_PRESSBUTTON, PSBTN_APPLYNOW, 0);
        }
        return TRUE;
    default:
        if (Applied(message, lparam)) return Commit();
    }
    return FALSE;
}

SIZE TemplateSize(const DLGTEMPLATE* tmpl) {
    const BYTE* bytes = (const BYTE*)tmpl;
    int at = ((const WORD*)tmpl)[1] == 0xFFFF ? 22 : 14;
    SIZE size = {*(const short*)(bytes + at), *(const short*)(bytes + at + 2)};
    return size;
}

int CALLBACK SheetCallback(HWND sheet, UINT message, LPARAM) {
    if (message == PSCB_INITIALIZED) {
        g_sheet = sheet;
        CenterWindow(sheet);
        ApplyDarkSheet(sheet);
        FitSheet(sheet, g_pageSize.cx, g_pageSize.cy);
    }
    return 0;
}

}

void ShowConfiguration(HWND owner) {
    if (g_sheet) {
        SetForegroundWindow(g_sheet);
        return;
    }
    static const struct {
        UINT dialog;
        UINT title;
        DLGPROC proc;
    } kPages[] = {
        {2001, 6300, GeneralProc},
        {2002, 6400, LayoutProc},
        {2003, 6500, DatabaseProc},
        {2004, 6600, TooltipProc},
        {2005, 6700, AdvancedProc},
    };
    std::wstring titles[5];
    PROPSHEETPAGEW pages[5] = {};
    for (int i = 0; i < 5; ++i) {
        titles[i] = Str(kPages[i].title);
        pages[i].dwSize = sizeof(PROPSHEETPAGEW);
        pages[i].dwFlags = PSP_DLGINDIRECT | PSP_USETITLE;
        pages[i].hInstance = g_module;
        pages[i].pResource = DialogTemplate(kPages[i].dialog);
        pages[i].pszTitle = titles[i].c_str();
        pages[i].pfnDlgProc = kPages[i].proc;
        if (!pages[i].pResource) return;
        SIZE size = TemplateSize(pages[i].pResource);
        if (size.cx > g_pageSize.cx) g_pageSize.cx = size.cx;
        if (size.cy > g_pageSize.cy) g_pageSize.cy = size.cy;
    }
    PROPSHEETHEADERW header = {};
    header.dwSize = sizeof(header);
    header.dwFlags = PSH_PROPSHEETPAGE | PSH_USEHICON | PSH_USECALLBACK | PSH_NOCONTEXTHELP;
    header.hwndParent = owner;
    header.hInstance = g_module;
    header.hIcon = LoadUiIcon(100, 16);
    header.pszCaption = L"NetSpeedMonitor";
    header.nPages = 5;
    header.ppsp = pages;
    header.pfnCallback = SheetCallback;
    ShowPropertySheet(&header);
    g_sheet = nullptr;
    RefreshBand();
}
