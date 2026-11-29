#include "nsm.h"
#include <commctrl.h>
#include <commdlg.h>
#include <cstdio>
#include <cwchar>

namespace {

HWND g_traffic = nullptr;
ListSort g_trafficSort;

void SetIcon(HWND dialog) {
    SendMessageW(dialog, WM_SETICON, ICON_SMALL, (LPARAM)LoadUiIcon(100, 16));
    SendMessageW(dialog, WM_SETICON, ICON_BIG, (LPARAM)LoadUiIcon(100, 32));
    SetWindowTextW(dialog, L"NetSpeedMonitor");
    CenterWindow(dialog);
}

std::wstring SelectedName(HWND dialog, int id) {
    LRESULT at = SendDlgItemMessageW(dialog, id, CB_GETCURSEL, 0, 0);
    if (at == CB_ERR) return L"";
    std::wstring text(SendDlgItemMessageW(dialog, id, CB_GETLBTEXTLEN, at, 0), L'\0');
    SendDlgItemMessageW(dialog, id, CB_GETLBTEXT, at, (LPARAM)&text[0]);
    return text;
}

void FillNames(HWND dialog, int id, const std::wstring& current) {
    SendDlgItemMessageW(dialog, id, CB_RESETCONTENT, 0, 0);
    for (const Adapter& adapter : ListAdapters()) SendDlgItemMessageW(dialog, id, CB_ADDSTRING, 0, (LPARAM)adapter.name.c_str());
    for (const TrafficRow& row : AppDatabase().AllRows()) {
        if (SendDlgItemMessageW(dialog, id, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)row.name.c_str()) == CB_ERR) SendDlgItemMessageW(dialog, id, CB_ADDSTRING, 0, (LPARAM)row.name.c_str());
    }
    if (SendDlgItemMessageW(dialog, id, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)current.c_str()) == CB_ERR) SendDlgItemMessageW(dialog, id, CB_SETCURSEL, 0, 0);
}

void Step(HWND dialog, int id, int direction) {
    LRESULT count = SendDlgItemMessageW(dialog, id, CB_GETCOUNT, 0, 0);
    if (count <= 0) return;
    LRESULT at = SendDlgItemMessageW(dialog, id, CB_GETCURSEL, 0, 0);
    SendDlgItemMessageW(dialog, id, CB_SETCURSEL, at == CB_ERR ? 0 : (at + direction + count) % count, 0);
}

void AddColumn(HWND list, int index, const std::wstring& title, int width, int format) {
    LVCOLUMNW column = {};
    column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    column.fmt = format;
    column.cx = width;
    column.pszText = (LPWSTR)title.c_str();
    ListView_InsertColumn(list, index, &column);
}

void FillList(HWND dialog) {
    FlushTraffic();
    HWND list = GetDlgItem(dialog, 4607);
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    bool byMonth = IsDlgButtonChecked(dialog, 4610) == BST_CHECKED;
    int unit = (int)SendDlgItemMessageW(dialog, 4612, CB_GETCURSEL, 0, 0);
    bool collapse = AppSettings().Int(TrafficCollapse) == 1;
    ListView_RemoveAllGroups(list);
    ListView_EnableGroupView(list, TRUE);
    int index = 0;
    int group = 100;
    int last = -1;
    for (const TrafficRow& row : AppDatabase().Rows(SelectedName(dialog, 4601), byMonth)) {
        std::wstring month = Str(6100 + (row.month >= 1 && row.month <= 12 ? row.month - 1 : 0));
        int key = byMonth ? row.year : row.year * 100 + row.month;
        if (key != last) {
            last = key;
            ++group;
            wchar_t title[96];
            if (byMonth) swprintf(title, 96, L"%d", row.year);
            else swprintf(title, 96, L"%ls %d", month.c_str(), row.year);
            LVGROUP header = {};
            header.cbSize = sizeof(header);
            header.mask = LVGF_HEADER | LVGF_GROUPID | LVGF_STATE;
            header.pszHeader = title;
            header.iGroupId = group;
            header.stateMask = LVGS_COLLAPSIBLE | LVGS_COLLAPSED;
            header.state = LVGS_COLLAPSIBLE | (collapse && group > 101 ? LVGS_COLLAPSED : 0);
            ListView_InsertGroup(list, -1, &header);
        }
        wchar_t date[96];
        if (byMonth) swprintf(date, 96, L"%ls", month.c_str());
        else swprintf(date, 96, L"%d", row.day);
        LVITEMW item = {};
        item.mask = LVIF_TEXT | LVIF_GROUPID | LVIF_PARAM;
        item.iItem = index;
        item.iGroupId = group;
        item.lParam = row.year * 10000 + row.month * 100 + row.day;
        item.pszText = date;
        ListView_InsertItem(list, &item);
        std::wstring cells[3] = {FormatBytes(row.sent, unit), FormatBytes(row.recv, unit), FormatBytes(row.sent + row.recv, unit)};
        for (int c = 0; c < 3; ++c) ListView_SetItemText(list, index, c + 1, (LPWSTR)cells[c].c_str());
        ++index;
    }
    SortList(list, g_trafficSort, -1);
    ListView_SetColumnWidth(list, 3, LVSCW_AUTOSIZE_USEHEADER);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
    SetDlgItemTextW(dialog, 4606, DatabaseStatus().c_str());
}

INT_PTR CALLBACK TrafficProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR link = LinkMessage(dialog, message, wparam, lparam);
    if (link) return link;
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    Settings& settings = AppSettings();
    switch (message) {
    case WM_INITDIALOG: {
        g_traffic = dialog;
        g_trafficSort = ListSort();
        g_trafficSort.keyed = true;
        SetIcon(dialog);
        SendDlgItemMessageW(dialog, 4604, BM_SETIMAGE, IMAGE_ICON, (LPARAM)LoadUiIcon(106, 16));
        FillNames(dialog, 4601, settings.Text(CoreInterface));
        HWND list = GetDlgItem(dialog, 4607);
        ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        RECT rect;
        GetClientRect(list, &rect);
        int width = (rect.right - GetSystemMetrics(SM_CXVSCROLL)) / 4;
        AddColumn(list, 0, L"", width, LVCFMT_LEFT);
        AddColumn(list, 1, Str(6112), width, LVCFMT_RIGHT);
        AddColumn(list, 2, Str(6113), width, LVCFMT_RIGHT);
        AddColumn(list, 3, Str(6114), width, LVCFMT_RIGHT);
        CheckRadioButton(dialog, 4609, 4610, settings.Int(TrafficGroup) ? 4610 : 4609);
        for (const wchar_t* name : {L"Byte", L"KB", L"MB", L"GB"}) SendDlgItemMessageW(dialog, 4612, CB_ADDSTRING, 0, (LPARAM)name);
        SendDlgItemMessageW(dialog, 4612, CB_SETCURSEL, settings.Int(TrafficUnit), 0);
        static const int links[] = {4614, 4615, 4616};
        PrepareLinks(dialog, links, 3);
        FillList(dialog);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case 4601:
            if (HIWORD(wparam) == CBN_SELCHANGE) FillList(dialog);
            break;
        case 4602: Step(dialog, 4601, -1); FillList(dialog); break;
        case 4603: Step(dialog, 4601, 1); FillList(dialog); break;
        case 4604: FillNames(dialog, 4601, SelectedName(dialog, 4601)); FillList(dialog); break;
        case 4609:
        case 4610:
            settings.SetInt(TrafficGroup, IsDlgButtonChecked(dialog, 4610) == BST_CHECKED ? 1 : 0);
            settings.Save();
            FillList(dialog);
            break;
        case 4612:
            if (HIWORD(wparam) == CBN_SELCHANGE) {
                settings.SetInt(TrafficUnit, (int)SendDlgItemMessageW(dialog, 4612, CB_GETCURSEL, 0, 0));
                settings.Save();
                FillList(dialog);
            }
            break;
        case 4614:
            if (HIWORD(wparam) == STN_CLICKED) {
                ShowImport(dialog);
                FillList(dialog);
            }
            break;
        case 4615:
            if (HIWORD(wparam) == STN_CLICKED) ShowExport(dialog);
            break;
        case 4616:
            if (HIWORD(wparam) == STN_CLICKED && ClearDatabase(dialog)) FillList(dialog);
            break;
        case 4617:
            ShowMessage(dialog, 6115, MB_OK | MB_ICONWARNING);
            break;
        case 4618:
        case IDCANCEL:
            EndDialog(dialog, 0);
            break;
        }
        return TRUE;
    case WM_NOTIFY: {
        NMHDR* header = (NMHDR*)lparam;
        if (header->idFrom != 4607) break;
        if (header->code == LVN_COLUMNCLICK) {
            SortList(header->hwndFrom, g_trafficSort, ((NMLISTVIEW*)lparam)->iSubItem);
            return TRUE;
        }
        if (DarkGroupDraw(dialog, lparam)) return TRUE;
        break;
    }
    case WM_DESTROY:
        g_traffic = nullptr;
        break;
    }
    return FALSE;
}

std::wstring PickFile(HWND owner, HWND edit, bool save) {
    wchar_t path[MAX_PATH] = L"";
    GetWindowTextW(edit, path, MAX_PATH);
    OPENFILENAMEW open = {};
    open.lStructSize = sizeof(open);
    open.hwndOwner = owner;
    open.lpstrFilter = L"CSV (*.csv)\0*.csv\0";
    open.lpstrFile = path;
    open.nMaxFile = MAX_PATH;
    open.lpstrDefExt = L"csv";
    open.Flags = save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY : OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (!(save ? GetSaveFileNameW(&open) : GetOpenFileNameW(&open))) return L"";
    SetWindowTextW(edit, path);
    return path;
}

std::string Utf8(const std::wstring& text) {
    int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string out(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), &out[0], size, nullptr, nullptr);
    return out;
}

std::wstring Wide(const std::string& text) {
    int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring out(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), &out[0], size);
    return out;
}

bool ParseLine(const std::string& line, TrafficRow& row) {
    if (line.size() < 3 || line[0] != '"') return false;
    size_t close = line.find('"', 1);
    if (close == std::string::npos || close + 1 >= line.size() || line[close + 1] != ',') return false;
    row.name = Wide(line.substr(1, close - 1));
    double sent = 0;
    double recv = 0;
    if (sscanf(line.c_str() + close + 2, "%d,%d,%d,%lf,%lf", &row.year, &row.month, &row.day, &sent, &recv) != 5) return false;
    if (row.name.empty() || row.month < 1 || row.month > 12 || row.day < 1 || row.day > 31 || sent < 0 || recv < 0) return false;
    row.sent = sent;
    row.recv = recv;
    return true;
}

void SetCount(HWND dialog, int id, int value) {
    SetDlgItemTextW(dialog, id, std::to_wstring(value).c_str());
}

void RunImport(HWND dialog) {
    wchar_t path[MAX_PATH] = L"";
    GetDlgItemTextW(dialog, 4802, path, MAX_PATH);
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        SetCount(dialog, 4813, 1);
        return;
    }
    std::string data;
    DWORD size = GetFileSize(file, nullptr);
    if (size != INVALID_FILE_SIZE && size < (64u << 20)) {
        data.resize(size);
        DWORD read = 0;
        if (!ReadFile(file, &data[0], size, &read, nullptr)) read = 0;
        data.resize(read);
    }
    CloseHandle(file);
    if (data.size() >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) data.erase(0, 3);
    SetDlgItemTextW(dialog, 4807, Str(6141).c_str());
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < data.size()) {
        size_t end = data.find('\n', start);
        if (end == std::string::npos) end = data.size();
        std::string line = data.substr(start, end - start);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) lines.push_back(line);
        start = end + 1;
    }
    bool replace = IsDlgButtonChecked(dialog, 4805) == BST_CHECKED;
    HWND progress = GetDlgItem(dialog, 4808);
    SendMessageW(progress, PBM_SETRANGE32, 0, (LPARAM)(lines.empty() ? 1 : lines.size()));
    int imported = 0;
    int errors = 0;
    FlushTraffic();
    AppDatabase().Begin();
    for (size_t i = 0; i < lines.size(); ++i) {
        TrafficRow row;
        if (ParseLine(lines[i], row)) {
            if (AppDatabase().Add(row.name, row.year, row.month, row.day, row.sent, row.recv, replace)) ++imported;
            else ++errors;
        } else if (i > 0 || lines[i].find_first_of("0123456789") != std::string::npos) {
            ++errors;
        }
        SendMessageW(progress, PBM_SETPOS, i + 1, 0);
    }
    AppDatabase().Commit();
    SetCount(dialog, 4811, imported);
    SetCount(dialog, 4813, errors);
    SetDlgItemTextW(dialog, 4807, Str(6142).c_str());
}

void RunExport(HWND dialog) {
    wchar_t path[MAX_PATH] = L"";
    GetDlgItemTextW(dialog, 4702, path, MAX_PATH);
    SetDlgItemTextW(dialog, 4706, Str(6151).c_str());
    FlushTraffic();
    std::vector<TrafficRow> rows = AppDatabase().AllRows();
    std::string out;
    if (IsDlgButtonChecked(dialog, 4705) == BST_CHECKED) out += "\"Interface\",\"Year\",\"Month\",\"Day\",\"Sent (Bytes)\",\"Recv (Bytes)\"\r\n";
    HWND progress = GetDlgItem(dialog, 4707);
    SendMessageW(progress, PBM_SETRANGE32, 0, (LPARAM)(rows.empty() ? 1 : rows.size()));
    int exported = 0;
    for (const TrafficRow& row : rows) {
        char line[512];
        std::string name = Utf8(row.name);
        snprintf(line, sizeof(line), "\"%s\",%d,%d,%d,%.0f,%.0f\r\n", name.c_str(), row.year, row.month, row.day, row.sent, row.recv);
        out += line;
        SendMessageW(progress, PBM_SETPOS, ++exported, 0);
    }
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD written = 0;
    bool ok = file != INVALID_HANDLE_VALUE && WriteFile(file, out.data(), (DWORD)out.size(), &written, nullptr) && written == out.size();
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    SetCount(dialog, 4710, ok ? exported : 0);
    SetCount(dialog, 4712, ok ? 0 : 1);
    SetDlgItemTextW(dialog, 4706, Str(6152).c_str());
}

INT_PTR CALLBACK WizardProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR link = LinkMessage(dialog, message, wparam, lparam);
    if (link) return link;
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    bool import = GetDlgItem(dialog, 4802) != nullptr;
    int edit = import ? 4802 : 4702;
    int start = import ? 4809 : 4708;
    switch (message) {
    case WM_INITDIALOG: {
        SetIcon(dialog);
        SendDlgItemMessageW(dialog, import ? 4803 : 4703, BM_SETIMAGE, IMAGE_ICON, (LPARAM)LoadUiIcon(103, 16));
        SetDlgItemTextW(dialog, import ? 4807 : 4706, Str(import ? 6140 : 6150).c_str());
        if (import) CheckRadioButton(dialog, 4805, 4806, 4805);
        else CheckDlgButton(dialog, 4705, BST_CHECKED);
        EnableWindow(GetDlgItem(dialog, start), FALSE);
        static const int links[] = {4814, 4713};
        PrepareLinks(dialog, links, 2);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case 4803:
        case 4703:
            if (!PickFile(dialog, GetDlgItem(dialog, edit), !import).empty()) EnableWindow(GetDlgItem(dialog, start), TRUE);
            break;
        case 4809:
            RunImport(dialog);
            break;
        case 4708:
            RunExport(dialog);
            break;
        case 4814:
        case 4713:
            if (HIWORD(wparam) == STN_CLICKED) OpenUrl(kDocsCom, kDocsDe);
            break;
        case 4815:
        case 4714:
        case IDCANCEL:
            EndDialog(dialog, 0);
            break;
        }
        return TRUE;
    }
    return FALSE;
}

void Wizard(HWND owner, UINT id) {
    const DLGTEMPLATE* tmpl = DialogTemplate(id);
    ThemeScope scope;
    if (tmpl) DialogBoxIndirectParamW(g_module, tmpl, owner, WizardProc, 0);
}

}

void ShowTraffic(HWND) {
    if (g_traffic) {
        SetForegroundWindow(g_traffic);
        return;
    }
    const DLGTEMPLATE* tmpl = DialogTemplate(2006);
    ThemeScope scope;
    if (tmpl) DialogBoxIndirectParamW(g_module, tmpl, nullptr, TrafficProc, 0);
}

void ShowImport(HWND owner) {
    Wizard(owner, 2007);
}

void ShowExport(HWND owner) {
    Wizard(owner, 2008);
}

bool ClearDatabase(HWND owner) {
    if (ShowMessage(owner, 6130, MB_YESNO | MB_ICONWARNING) != IDYES) return false;
    FlushTraffic();
    bool ok = AppDatabase().Clear();
    ShowMessage(owner, ok ? 6131 : 6132, MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    return ok;
}
