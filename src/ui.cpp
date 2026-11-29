#include "nsm.h"
#include <shellapi.h>
#include <commctrl.h>

const wchar_t kWebsiteCom[] = L"http://www.floriangilles.com/software/netspeedmonitor";
const wchar_t kWebsiteDe[] = L"http://www.floriangilles.de/software/netspeedmonitor";
const wchar_t kDocsCom[] = L"http://www.floriangilles.com/software/netspeedmonitor/documentation";
const wchar_t kDocsDe[] = L"http://www.floriangilles.de/software/netspeedmonitor/documentation";
const wchar_t kNotesCom[] = L"http://www.floriangilles.com/software/netspeedmonitor/releasenotes";
const wchar_t kNotesDe[] = L"http://www.floriangilles.de/software/netspeedmonitor/releasenotes";

namespace {

const LANGID kEnglish = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);

HRSRC Find(LPCWSTR type, LPCWSTR name) {
    HRSRC found = FindResourceExW(g_module, type, name, UiLanguage());
    if (!found) found = FindResourceExW(g_module, type, name, kEnglish);
    return found;
}

bool ReadString(UINT id, LANGID lang, std::wstring& out) {
    HRSRC found = FindResourceExW(g_module, RT_STRING, MAKEINTRESOURCEW(id / 16 + 1), lang);
    if (!found) return false;
    const WORD* data = (const WORD*)LockResource(LoadResource(g_module, found));
    if (!data) return false;
    for (UINT i = 0; i < id % 16; ++i) data += 1 + *data;
    if (!*data) return false;
    out.assign((const wchar_t*)(data + 1), *data);
    return true;
}

struct Link {
    HWND control;
    HFONT font;
};

const wchar_t kLinkProp[] = L"NetSpeedMonitorLink";

}

LANGID UiLanguage() {
    const std::wstring& code = AppSettings().Text(CoreLanguage);
    if (code == L"de-de") return MAKELANGID(LANG_GERMAN, SUBLANG_GERMAN);
    if (code == L"it-it") return MAKELANGID(LANG_ITALIAN, SUBLANG_ITALIAN);
    if (code == L"ru-ru") return MAKELANGID(LANG_RUSSIAN, SUBLANG_DEFAULT);
    if (code == L"es-es") return MAKELANGID(LANG_SPANISH, SUBLANG_SPANISH_MODERN);
    return kEnglish;
}

std::wstring Str(UINT id) {
    std::wstring out;
    if (!ReadString(id, UiLanguage(), out)) ReadString(id, kEnglish, out);
    return out;
}

std::wstring Message(UINT id) {
    UINT parts = 0;
    switch (id) {
    case 6330: parts = 13300; break;
    case 6501: parts = 15010; break;
    case 6601: parts = 16010; break;
    case 6602: parts = 16020; break;
    default: return Str(id);
    }
    std::wstring out;
    for (UINT part = parts; part < parts + 10; ++part) {
        std::wstring text = Str(part);
        if (text.empty()) break;
        if (!out.empty()) out += L"\n\n";
        out += text;
    }
    return out;
}

const DLGTEMPLATE* DialogTemplate(UINT id) {
    HRSRC found = Find(RT_DIALOG, MAKEINTRESOURCEW(id));
    return found ? (const DLGTEMPLATE*)LockResource(LoadResource(g_module, found)) : nullptr;
}

HMENU LoadUiMenu(UINT id) {
    HRSRC found = Find(RT_MENU, MAKEINTRESOURCEW(id));
    return found ? LoadMenuIndirectW(LockResource(LoadResource(g_module, found))) : nullptr;
}

HICON LoadUiIcon(UINT id, int size) {
    static std::vector<std::pair<UINT, HICON>> loaded;
    int pixels = size <= 16 ? GetSystemMetrics(SM_CXSMICON) : GetSystemMetrics(SM_CXICON);
    if (pixels <= 0) pixels = size;
    UINT key = id * 1024 + (UINT)pixels;
    for (const auto& icon : loaded) {
        if (icon.first == key) return icon.second;
    }
    HICON icon = (HICON)LoadImageW(g_module, MAKEINTRESOURCEW(id), IMAGE_ICON, pixels, pixels, 0);
    if (icon) loaded.push_back({key, icon});
    return icon;
}

int ShowMessage(HWND owner, UINT id, UINT flags) {
    ThemeScope scope;
    std::wstring text = Message(id);
    std::wstring title = L"NetSpeedMonitor";
    size_t split = text.find(L"\n\n");
    if (split != std::wstring::npos && split < 60) {
        title = text.substr(0, split);
        text = text.substr(split + 2);
    }
    return MessageBoxW(owner, text.c_str(), title.c_str(), flags);
}

void CenterWindow(HWND window) {
    RECT rect;
    if (!GetWindowRect(window, &rect)) return;
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    RECT area;
    HWND owner = GetWindow(window, GW_OWNER);
    if (owner) owner = GetAncestor(owner, GA_ROOT);
    if (owner && IsWindowVisible(owner) && !IsIconic(owner)) {
        GetWindowRect(owner, &area);
        GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &info);
    } else {
        POINT cursor;
        GetCursorPos(&cursor);
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &info);
        area = info.rcWork;
    }
    int width = rect.right - rect.left;
    int height = rect.bottom - rect.top;
    int x = area.left + (area.right - area.left - width) / 2;
    int y = area.top + (area.bottom - area.top - height) / 2;
    if (x + width > info.rcWork.right) x = info.rcWork.right - width;
    if (y + height > info.rcWork.bottom) y = info.rcWork.bottom - height;
    if (x < info.rcWork.left) x = info.rcWork.left;
    if (y < info.rcWork.top) y = info.rcWork.top;
    SetWindowPos(window, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void OpenUrl(const wchar_t* com, const wchar_t* de) {
    ShellExecuteW(nullptr, L"open", AppSettings().Text(CoreLanguage) == L"de-de" ? de : com, nullptr, nullptr, SW_SHOWNORMAL);
}

void PrepareLinks(HWND dialog, const int* ids, int count) {
    for (int i = 0; i < count; ++i) {
        HWND control = GetDlgItem(dialog, ids[i]);
        if (!control) continue;
        SetWindowLongPtrW(control, GWL_STYLE, GetWindowLongPtrW(control, GWL_STYLE) | SS_NOTIFY);
        LOGFONTW font = {};
        GetObjectW((HFONT)SendMessageW(control, WM_GETFONT, 0, 0), sizeof(font), &font);
        font.lfUnderline = TRUE;
        Link* link = new Link{control, CreateFontIndirectW(&font)};
        SendMessageW(control, WM_SETFONT, (WPARAM)link->font, FALSE);
        SetPropW(control, kLinkProp, link);
    }
}

INT_PTR LinkMessage(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CTLCOLORSTATIC:
        if (GetPropW((HWND)lparam, kLinkProp)) {
            SetTextColor((HDC)wparam, LinkColor());
            SetBkMode((HDC)wparam, TRANSPARENT);
            return (INT_PTR)GetStockObject(NULL_BRUSH);
        }
        break;
    case WM_SETCURSOR:
        if (GetPropW((HWND)wparam, kLinkProp)) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, TRUE);
            return TRUE;
        }
        break;
    case WM_DESTROY:
        EnumChildWindows(dialog, [](HWND child, LPARAM) -> BOOL {
            Link* link = (Link*)RemovePropW(child, kLinkProp);
            if (link) {
                DeleteObject(link->font);
                delete link;
            }
            return TRUE;
        }, 0);
        break;
    }
    return 0;
}
