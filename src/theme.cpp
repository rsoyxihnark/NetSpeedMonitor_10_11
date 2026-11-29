#include "nsm.h"
#include <commctrl.h>
#include <uxtheme.h>

namespace {

const COLORREF kBack = RGB(32, 32, 32);
const COLORREF kControl = RGB(45, 45, 45);
const COLORREF kText = RGB(240, 240, 240);
const COLORREF kDim = RGB(140, 140, 140);
const COLORREF kLine = RGB(80, 80, 80);
const COLORREF kAccent = RGB(96, 205, 255);
const wchar_t kOldProc[] = L"NetSpeedMonitorDarkProc";

HANDLE g_context = INVALID_HANDLE_VALUE;
bool g_contextTried = false;
HMODULE g_comctl = nullptr;
HBRUSH g_back = nullptr;
HBRUSH g_control = nullptr;

HANDLE Context() {
    if (!g_contextTried) {
        g_contextTried = true;
        ACTCTXW context = {};
        context.cbSize = sizeof(context);
        context.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
        context.hModule = g_module;
        context.lpResourceName = MAKEINTRESOURCEW(2);
        g_context = CreateActCtxW(&context);
    }
    return g_context;
}

FARPROC Comctl(const char* name) {
    if (!g_comctl) {
        ThemeScope scope;
        g_comctl = LoadLibraryW(L"comctl32.dll");
    }
    return g_comctl ? GetProcAddress(g_comctl, name) : nullptr;
}

HBRUSH BackBrush() {
    if (!g_back) g_back = CreateSolidBrush(kBack);
    return g_back;
}

HBRUSH ControlBrush() {
    if (!g_control) g_control = CreateSolidBrush(kControl);
    return g_control;
}

DWORD WindowsBuild() {
    typedef LONG(WINAPI * GetVersion)(OSVERSIONINFOW*);
    static DWORD build = 0;
    if (!build) {
        OSVERSIONINFOW info = {};
        info.dwOSVersionInfoSize = sizeof(info);
        GetVersion get = (GetVersion)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
        if (get && get(&info) == 0) build = info.dwBuildNumber;
        if (!build) build = 1;
    }
    return build;
}

void AllowDark(HWND window, bool on) {
    typedef BOOL(WINAPI * Allow)(HWND, BOOL);
    static Allow allow = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (WindowsBuild() >= 17763) allow = (Allow)(void*)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(133));
    }
    if (allow) allow(window, on);
}

void DarkTitle(HWND window, bool on) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    typedef HRESULT(WINAPI * SetAttribute)(HWND, DWORD, LPCVOID, DWORD);
    SetAttribute set = (SetAttribute)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    BOOL value = on;
    if (set && FAILED(set(window, 20, &value, sizeof(value)))) set(window, 19, &value, sizeof(value));
    FreeLibrary(dwm);
}

void Subclass(HWND window, WNDPROC proc) {
    if (GetPropW(window, kOldProc)) return;
    SetPropW(window, kOldProc, (HANDLE)SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)proc));
}

LRESULT CallOld(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    WNDPROC old = (WNDPROC)GetPropW(window, kOldProc);
    if (message == WM_NCDESTROY && old) {
        RemovePropW(window, kOldProc);
        SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)old);
    }
    return old ? CallWindowProcW(old, window, message, wparam, lparam) : DefWindowProcW(window, message, wparam, lparam);
}

void Glyph(HDC dc, RECT box, bool radio, bool checked, bool enabled) {
    const int scale = 4;
    int size = box.right - box.left;
    int big = size * scale;
    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, big, big);
    HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
    RECT all = {0, 0, big, big};
    FillRect(memory, &all, BackBrush());
    COLORREF edge = enabled ? (checked ? kAccent : RGB(170, 170, 170)) : kLine;
    HBRUSH fill = CreateSolidBrush(checked && enabled ? kAccent : kBack);
    HPEN pen = CreatePen(PS_SOLID, scale, edge);
    HGDIOBJ oldPen = SelectObject(memory, pen);
    HGDIOBJ oldBrush = SelectObject(memory, fill);
    int inset = scale / 2;
    if (radio) Ellipse(memory, inset, inset, big - inset, big - inset);
    else RoundRect(memory, inset, inset, big - inset, big - inset, big / 3, big / 3);
    if (checked) {
        if (radio) {
            HBRUSH dot = CreateSolidBrush(enabled ? kBack : kDim);
            SelectObject(memory, dot);
            SelectObject(memory, GetStockObject(NULL_PEN));
            int ring = big * 3 / 10;
            Ellipse(memory, ring, ring, big - ring, big - ring);
            SelectObject(memory, oldBrush);
            DeleteObject(dot);
        } else {
            HPEN tick = CreatePen(PS_SOLID, big / 8, enabled ? kBack : kDim);
            SelectObject(memory, tick);
            POINT points[3] = {{big * 26 / 100, big * 52 / 100}, {big * 43 / 100, big * 69 / 100}, {big * 75 / 100, big * 33 / 100}};
            Polyline(memory, points, 3);
            SelectObject(memory, pen);
            DeleteObject(tick);
        }
    }
    SelectObject(memory, oldPen);
    SelectObject(memory, oldBrush);
    DeleteObject(pen);
    DeleteObject(fill);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchBlt(dc, box.left, box.top, size, size, memory, 0, 0, big, big, SRCCOPY);
    SelectObject(memory, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void PaintButton(HWND window, HDC dc) {
    RECT client;
    GetClientRect(window, &client);
    FillRect(dc, &client, BackBrush());
    LONG style = GetWindowLongW(window, GWL_STYLE);
    int type = style & BS_TYPEMASK;
    wchar_t text[256] = L"";
    int length = GetWindowTextW(window, text, 256);
    HGDIOBJ oldFont = SelectObject(dc, (HFONT)SendMessageW(window, WM_GETFONT, 0, 0));
    SetBkMode(dc, TRANSPARENT);
    bool enabled = IsWindowEnabled(window) != FALSE;
    SetTextColor(dc, enabled ? kText : kDim);
    if (type == BS_GROUPBOX) {
        SIZE size = {0, 0};
        GetTextExtentPoint32W(dc, text, length, &size);
        HPEN pen = CreatePen(PS_SOLID, 1, kLine);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, client.left, client.top + size.cy / 2, client.right, client.bottom, 8, 8);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(pen);
        if (length) {
            RECT label = {client.left + 6, client.top, client.left + 10 + size.cx, client.top + size.cy};
            FillRect(dc, &label, BackBrush());
            TextOutW(dc, client.left + 8, client.top, text, length);
        }
    } else {
        bool radio = type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
        int box = MulDiv(13, GetDeviceCaps(dc, LOGPIXELSY), 96);
        int top = (client.bottom - client.top - box) / 2;
        RECT glyph = {client.left, top, client.left + box, top + box};
        Glyph(dc, glyph, radio, SendMessageW(window, BM_GETCHECK, 0, 0) == BST_CHECKED, enabled);
        RECT label = {glyph.right + box / 3 + 1, client.top, client.right, client.bottom};
        DrawTextW(dc, text, length, &label, DT_SINGLELINE | DT_VCENTER | DT_HIDEPREFIX);
        if (GetFocus() == window && !(SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
            RECT measure = label;
            DrawTextW(dc, text, length, &measure, DT_SINGLELINE | DT_VCENTER | DT_CALCRECT | DT_HIDEPREFIX);
            measure.top = label.top;
            measure.bottom = label.bottom;
            SetTextColor(dc, kText);
            DrawFocusRect(dc, &measure);
        }
    }
    SelectObject(dc, oldFont);
}

LRESULT CALLBACK ButtonProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCDESTROY || !DarkModeActive()) return CallOld(window, message, wparam, lparam);
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        PaintButton(window, dc);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_PRINTCLIENT:
        PaintButton(window, (HDC)wparam);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case BM_SETCHECK:
    case BM_SETSTATE:
    case BM_CLICK:
    case WM_ENABLE:
    case WM_SETTEXT:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_UPDATEUISTATE: {
        LRESULT result = CallOld(window, message, wparam, lparam);
        InvalidateRect(window, nullptr, FALSE);
        UpdateWindow(window);
        return result;
    }
    }
    return CallOld(window, message, wparam, lparam);
}

LRESULT CALLBACK TabProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCDESTROY || !DarkModeActive()) return CallOld(window, message, wparam, lparam);
    if (message == WM_ERASEBKGND) return 1;
    if (message != WM_PAINT) return CallOld(window, message, wparam, lparam);
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(window, &paint);
    RECT client;
    GetClientRect(window, &client);
    FillRect(dc, &client, BackBrush());
    HGDIOBJ oldFont = SelectObject(dc, (HFONT)SendMessageW(window, WM_GETFONT, 0, 0));
    SetBkMode(dc, TRANSPARENT);
    int selected = TabCtrl_GetCurSel(window);
    int count = TabCtrl_GetItemCount(window);
    RECT line = client;
    for (int i = 0; i < count; ++i) {
        RECT item;
        TabCtrl_GetItemRect(window, i, &item);
        line.top = item.bottom;
        wchar_t text[128] = L"";
        TCITEMW tab = {};
        tab.mask = TCIF_TEXT;
        tab.pszText = text;
        tab.cchTextMax = 128;
        TabCtrl_GetItem(window, i, &tab);
        if (i == selected) {
            FillRect(dc, &item, ControlBrush());
            RECT bar = {item.left + 6, item.bottom - 3, item.right - 6, item.bottom};
            HBRUSH accent = CreateSolidBrush(kAccent);
            FillRect(dc, &bar, accent);
            DeleteObject(accent);
        }
        SetTextColor(dc, i == selected ? kText : kDim);
        DrawTextW(dc, text, -1, &item, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_HIDEPREFIX);
    }
    RECT rule = {line.left, line.top, line.right, line.top + 1};
    HBRUSH edge = CreateSolidBrush(kLine);
    FillRect(dc, &rule, edge);
    DeleteObject(edge);
    SelectObject(dc, oldFont);
    EndPaint(window, &paint);
    return 0;
}

LRESULT CALLBACK ListProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NOTIFY && DarkModeActive()) {
        NMHDR* header = (NMHDR*)lparam;
        if (header->hwndFrom == ListView_GetHeader(window) && header->code == NM_CUSTOMDRAW) {
            NMCUSTOMDRAW* draw = (NMCUSTOMDRAW*)lparam;
            if (draw->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (draw->dwDrawStage == CDDS_ITEMPREPAINT) {
                FillRect(draw->hdc, &draw->rc, ControlBrush());
                RECT rule = {draw->rc.right - 1, draw->rc.top + 4, draw->rc.right, draw->rc.bottom - 4};
                HBRUSH edge = CreateSolidBrush(kLine);
                FillRect(draw->hdc, &rule, edge);
                DeleteObject(edge);
                wchar_t text[128] = L"";
                HDITEMW item = {};
                item.mask = HDI_TEXT | HDI_FORMAT;
                item.pszText = text;
                item.cchTextMax = 128;
                Header_GetItem(header->hwndFrom, (int)draw->dwItemSpec, &item);
                RECT label = draw->rc;
                InflateRect(&label, -6, 0);
                SetBkMode(draw->hdc, TRANSPARENT);
                SetTextColor(draw->hdc, kText);
                UINT align = (item.fmt & HDF_JUSTIFYMASK) == HDF_RIGHT ? DT_RIGHT : (item.fmt & HDF_JUSTIFYMASK) == HDF_CENTER ? DT_CENTER : DT_LEFT;
                DrawTextW(draw->hdc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | align);
                if (item.fmt & (HDF_SORTUP | HDF_SORTDOWN)) {
                    int middle = (draw->rc.left + draw->rc.right) / 2;
                    int top = draw->rc.top + 1;
                    POINT arrow[3];
                    if (item.fmt & HDF_SORTUP) {
                        arrow[0] = {middle - 4, top + 4};
                        arrow[1] = {middle + 4, top + 4};
                        arrow[2] = {middle, top};
                    } else {
                        arrow[0] = {middle - 4, top};
                        arrow[1] = {middle + 4, top};
                        arrow[2] = {middle, top + 4};
                    }
                    HBRUSH fill = CreateSolidBrush(kDim);
                    HGDIOBJ oldBrush = SelectObject(draw->hdc, fill);
                    HGDIOBJ oldPen = SelectObject(draw->hdc, GetStockObject(NULL_PEN));
                    Polygon(draw->hdc, arrow, 3);
                    SelectObject(draw->hdc, oldPen);
                    SelectObject(draw->hdc, oldBrush);
                    DeleteObject(fill);
                }
                return CDRF_SKIPDEFAULT;
            }
        }
    }
    return CallOld(window, message, wparam, lparam);
}

LRESULT CALLBACK SheetProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message != WM_NCDESTROY) {
        LRESULT dark = DarkMessage(window, message, wparam, lparam);
        if (dark) return dark;
    }
    return CallOld(window, message, wparam, lparam);
}

void Theme(HWND child, bool dark) {
    wchar_t name[64] = L"";
    GetClassNameW(child, name, 64);
    LONG style = GetWindowLongW(child, GWL_STYLE);
    if (!lstrcmpiW(name, L"Button")) {
        int type = style & BS_TYPEMASK;
        if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON) {
            AllowDark(child, dark);
            SetWindowTheme(child, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
        } else if (type == BS_CHECKBOX || type == BS_AUTOCHECKBOX || type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON || type == BS_GROUPBOX) {
            Subclass(child, ButtonProc);
        }
    } else if (!lstrcmpiW(name, L"ComboBox") || !lstrcmpiW(name, L"Edit")) {
        AllowDark(child, dark);
        SetWindowTheme(child, dark ? L"DarkMode_CFD" : nullptr, nullptr);
    } else if (!lstrcmpiW(name, WC_LISTVIEWW)) {
        AllowDark(child, dark);
        SetWindowTheme(child, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        HWND header = ListView_GetHeader(child);
        if (header) {
            AllowDark(header, dark);
            SetWindowTheme(header, dark ? L"DarkMode_ItemsView" : nullptr, nullptr);
        }
        ListView_SetBkColor(child, dark ? kBack : GetSysColor(COLOR_WINDOW));
        ListView_SetTextBkColor(child, dark ? kBack : GetSysColor(COLOR_WINDOW));
        ListView_SetTextColor(child, dark ? kText : GetSysColor(COLOR_WINDOWTEXT));
        Subclass(child, ListProc);
    } else if (!lstrcmpiW(name, WC_TABCONTROLW)) {
        Subclass(child, TabProc);
    }
}

}

FARPROC ComctlProc(const char* name) {
    return Comctl(name);
}

bool DarkGroupDraw(HWND dialog, LPARAM lparam) {
    NMLVCUSTOMDRAW* draw = (NMLVCUSTOMDRAW*)lparam;
    if (draw->nmcd.hdr.code != NM_CUSTOMDRAW || draw->nmcd.dwDrawStage != CDDS_PREPAINT || !DarkModeActive()) return false;
    LRESULT result = CDRF_NOTIFYITEMDRAW;
    if (draw->dwItemType == LVCDI_GROUP) {
        HWND list = draw->nmcd.hdr.hwndFrom;
        int id = (int)draw->nmcd.dwItemSpec;
        RECT rect;
        if (!ListView_GetGroupRect(list, id, LVGGR_HEADER, &rect)) return false;
        wchar_t text[128] = L"";
        LVGROUP group = {};
        group.cbSize = sizeof(group);
        group.mask = LVGF_HEADER | LVGF_STATE;
        group.stateMask = LVGS_COLLAPSED;
        group.pszHeader = text;
        group.cchHeader = 128;
        ListView_GetGroupInfo(list, id, &group);
        HDC dc = draw->nmcd.hdc;
        FillRect(dc, &rect, BackBrush());
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, kAccent);
        RECT label = rect;
        label.left += 8;
        DrawTextW(dc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_CALCRECT);
        label.top = rect.top;
        label.bottom = rect.bottom;
        DrawTextW(dc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
        int middle = (rect.top + rect.bottom) / 2;
        RECT rule = {label.right + 8, middle, rect.right - 24, middle + 1};
        if (rule.right > rule.left) {
            HBRUSH edge = CreateSolidBrush(kLine);
            FillRect(dc, &rule, edge);
            DeleteObject(edge);
        }
        int x = rect.right - 14;
        POINT chevron[3];
        if (group.state & LVGS_COLLAPSED) {
            chevron[0] = {x - 4, middle - 2};
            chevron[1] = {x, middle + 2};
            chevron[2] = {x + 4, middle - 2};
        } else {
            chevron[0] = {x - 4, middle + 2};
            chevron[1] = {x, middle - 2};
            chevron[2] = {x + 4, middle + 2};
        }
        HPEN pen = CreatePen(PS_SOLID, 1, kDim);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        Polyline(dc, chevron, 3);
        SelectObject(dc, oldPen);
        DeleteObject(pen);
        result = CDRF_SKIPDEFAULT;
    }
    SetWindowLongPtrW(dialog, DWLP_MSGRESULT, result);
    return true;
}

ThemeScope::ThemeScope() {
    HANDLE context = Context();
    if (context != INVALID_HANDLE_VALUE) ActivateActCtx(context, &cookie);
}

ThemeScope::~ThemeScope() {
    if (cookie) DeactivateActCtx(0, cookie);
}

bool DarkModeActive() {
    HIGHCONTRASTW contrast = {};
    contrast.cbSize = sizeof(contrast);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) && (contrast.dwFlags & HCF_HIGHCONTRASTON)) return false;
    DWORD light = 1;
    DWORD size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

void InitControls() {
    typedef BOOL(WINAPI * Init)(const INITCOMMONCONTROLSEX*);
    Init init = (Init)(void*)Comctl("InitCommonControlsEx");
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_STANDARD_CLASSES | ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS};
    ThemeScope scope;
    if (init) init(&controls);
}

INT_PTR ShowPropertySheet(PROPSHEETHEADERW* header) {
    typedef INT_PTR(WINAPI * Sheet)(PROPSHEETHEADERW*);
    Sheet sheet = (Sheet)(void*)Comctl("PropertySheetW");
    ThemeScope scope;
    return sheet ? sheet(header) : -1;
}

void ApplyDark(HWND dialog) {
    bool dark = DarkModeActive();
    bool page = (GetWindowLongW(dialog, GWL_STYLE) & WS_CHILD) != 0;
    HWND top = page ? GetParent(dialog) : dialog;
    AllowDark(dialog, dark);
    DarkTitle(top, dark);
    if (page) EnableThemeDialogTexture(dialog, dark ? ETDT_DISABLE : ETDT_ENABLETAB);
    EnumChildWindows(dialog, [](HWND child, LPARAM on) -> BOOL {
        Theme(child, on != 0);
        return TRUE;
    }, dark);
    RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

void ApplyDarkSheet(HWND sheet) {
    Subclass(sheet, SheetProc);
    ApplyDark(sheet);
}

INT_PTR DarkMessage(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_INITDIALOG:
        ApplyDark(dialog);
        return 0;
    case WM_SETTINGCHANGE:
        if (lparam && !lstrcmpiW((const wchar_t*)lparam, L"ImmersiveColorSet")) ApplyDark(dialog);
        return 0;
    case WM_THEMECHANGED:
        ApplyDark(dialog);
        return 0;
    }
    if (!DarkModeActive()) return 0;
    switch (message) {
    case WM_CTLCOLORDLG:
        return (INT_PTR)BackBrush();
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetTextColor((HDC)wparam, IsWindowEnabled((HWND)lparam) ? kText : kDim);
        SetBkColor((HDC)wparam, kBack);
        return (INT_PTR)BackBrush();
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        SetTextColor((HDC)wparam, kText);
        SetBkColor((HDC)wparam, kControl);
        return (INT_PTR)ControlBrush();
    }
    return 0;
}

COLORREF LinkColor() {
    return DarkModeActive() ? kAccent : GetSysColor(COLOR_HOTLIGHT);
}
