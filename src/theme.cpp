#include "nsm.h"
#include <commctrl.h>
#include <uxtheme.h>

namespace {

struct Palette {
    bool custom;
    bool dark;
    COLORREF back;
    COLORREF field;
    COLORREF text;
    COLORREF dim;
    COLORREF disabled;
    COLORREF line;
    COLORREF fill;
    COLORREF hover;
    COLORREF pressed;
    COLORREF idle;
    COLORREF border;
    COLORREF strong;
    COLORREF box;
    COLORREF boxHover;
    COLORREF accent;
    COLORREF accentHover;
    COLORREF accentPressed;
    COLORREF onAccent;
    COLORREF link;
};

const wchar_t kOldProc[] = L"NetSpeedMonitorDarkProc";
const wchar_t kPrimary[] = L"NetSpeedMonitorPrimary";
const wchar_t kGlyph[] = L"NetSpeedMonitorGlyph";
const wchar_t kPage[] = L"NetSpeedMonitorPage";
const wchar_t kPageSize[] = L"NetSpeedMonitorPageSize";
const UINT kFit = WM_APP + 40;

HANDLE g_context = INVALID_HANDLE_VALUE;
bool g_contextTried = false;
HMODULE g_comctl = nullptr;
Palette g_palette = {};
bool g_paletteReady = false;
HBRUSH g_back = nullptr;
HBRUSH g_field = nullptr;
COLORREF g_backColor = 0;
COLORREF g_fieldColor = 0;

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

COLORREF Blend(COLORREF top, COLORREF bottom, int percent) {
    return RGB((GetRValue(top) * percent + GetRValue(bottom) * (100 - percent)) / 100,
               (GetGValue(top) * percent + GetGValue(bottom) * (100 - percent)) / 100,
               (GetBValue(top) * percent + GetBValue(bottom) * (100 - percent)) / 100);
}

bool HighContrast() {
    HIGHCONTRASTW contrast = {};
    contrast.cbSize = sizeof(contrast);
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) && (contrast.dwFlags & HCF_HIGHCONTRASTON);
}

bool ReadAccent(COLORREF out[8]) {
    BYTE data[32] = {};
    DWORD size = sizeof(data);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentPalette", RRF_RT_REG_BINARY, nullptr, data, &size) != ERROR_SUCCESS || size < sizeof(data)) return false;
    for (int i = 0; i < 8; ++i) out[i] = RGB(data[i * 4], data[i * 4 + 1], data[i * 4 + 2]);
    return true;
}

void RefreshPalette() {
    Palette p = {};
    p.custom = !HighContrast();
    p.dark = DarkModeActive();
    COLORREF accents[8];
    bool system = ReadAccent(accents);
    if (p.dark) {
        p.back = RGB(32, 32, 32);
        p.field = RGB(45, 45, 45);
        p.text = RGB(255, 255, 255);
        p.dim = RGB(197, 197, 197);
        p.disabled = RGB(120, 120, 120);
        p.line = RGB(61, 61, 61);
        p.fill = RGB(45, 45, 45);
        p.hover = RGB(50, 50, 50);
        p.pressed = RGB(39, 39, 39);
        p.idle = RGB(42, 42, 42);
        p.border = RGB(58, 58, 58);
        p.strong = RGB(154, 154, 154);
        p.box = RGB(29, 29, 29);
        p.boxHover = RGB(42, 42, 42);
        p.accent = system ? accents[1] : RGB(96, 205, 255);
        p.link = system ? accents[0] : RGB(153, 235, 255);
        p.onAccent = RGB(0, 0, 0);
    } else {
        p.back = RGB(243, 243, 243);
        p.field = RGB(255, 255, 255);
        p.text = RGB(26, 26, 26);
        p.dim = RGB(96, 96, 96);
        p.disabled = RGB(160, 160, 160);
        p.line = RGB(224, 224, 224);
        p.fill = RGB(253, 253, 253);
        p.hover = RGB(247, 247, 247);
        p.pressed = RGB(240, 240, 240);
        p.idle = RGB(245, 245, 245);
        p.border = RGB(212, 212, 212);
        p.strong = RGB(134, 134, 134);
        p.box = RGB(247, 247, 247);
        p.boxHover = RGB(234, 234, 234);
        p.accent = system ? accents[4] : RGB(0, 95, 184);
        p.link = system ? accents[5] : RGB(0, 62, 146);
        p.onAccent = RGB(255, 255, 255);
    }
    p.accentHover = Blend(p.accent, p.back, 90);
    p.accentPressed = Blend(p.accent, p.back, 80);
    g_palette = p;
    g_paletteReady = true;
}

const Palette& Colors() {
    if (!g_paletteReady) RefreshPalette();
    return g_palette;
}

HBRUSH CachedBrush(HBRUSH& brush, COLORREF& held, COLORREF color) {
    if (brush && held != color) {
        DeleteObject(brush);
        brush = nullptr;
    }
    if (!brush) {
        brush = CreateSolidBrush(color);
        held = color;
    }
    return brush;
}

HBRUSH BackBrush() {
    return CachedBrush(g_back, g_backColor, Colors().back);
}

HBRUSH FieldBrush() {
    return CachedBrush(g_field, g_fieldColor, Colors().field);
}

int Dpi(HWND window) {
    typedef UINT(WINAPI * GetDpi)(HWND);
    static GetDpi get = (GetDpi)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    UINT dpi = get && window ? get(window) : 0;
    if (!dpi) {
        HDC dc = GetDC(nullptr);
        dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(nullptr, dc);
    }
    return dpi ? (int)dpi : 96;
}

int Scale(HWND window, int value) {
    return MulDiv(value, Dpi(window), 96);
}

int CALLBACK FoundFont(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM found) {
    *(bool*)found = true;
    return 0;
}

const wchar_t* IconFace() {
    static const wchar_t* const faces[2] = {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"};
    static int state = 0;
    if (!state) {
        state = 3;
        HDC dc = GetDC(nullptr);
        for (int i = 0; i < 2 && state == 3; ++i) {
            LOGFONTW query = {};
            query.lfCharSet = DEFAULT_CHARSET;
            lstrcpynW(query.lfFaceName, faces[i], LF_FACESIZE);
            bool found = false;
            EnumFontFamiliesExW(dc, &query, FoundFont, (LPARAM)&found, 0);
            if (found) state = i + 1;
        }
        ReleaseDC(nullptr, dc);
    }
    return state < 3 ? faces[state - 1] : nullptr;
}

HFONT IconFont(int pixels) {
    const wchar_t* face = IconFace();
    if (!face) return nullptr;
    LOGFONTW font = {};
    font.lfHeight = -pixels;
    font.lfWeight = FW_NORMAL;
    font.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(font.lfFaceName, face, LF_FACESIZE);
    return CreateFontIndirectW(&font);
}

HFONT WeightedFont(HFONT base, int weight) {
    LOGFONTW font = {};
    if (!base || !GetObjectW(base, sizeof(font), &font)) GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(font), &font);
    font.lfWeight = weight;
    return CreateFontIndirectW(&font);
}

wchar_t IconGlyph(UINT icon) {
    switch (icon) {
    case 101: return 0xE946;
    case 103: return 0xE8B7;
    case 104: return 0xE769;
    case 105: return 0xE768;
    case 106: return 0xE72C;
    }
    return 0;
}

void Shape(HDC dc, RECT box, int radius, COLORREF fill, COLORREF edge, int edgeWidth, COLORREF back, bool round) {
    const int k = 4;
    int width = box.right - box.left;
    int height = box.bottom - box.top;
    if (width <= 0 || height <= 0) return;
    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, width * k, height * k);
    HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
    RECT all = {0, 0, width * k, height * k};
    HBRUSH backBrush = CreateSolidBrush(back);
    FillRect(memory, &all, backBrush);
    DeleteObject(backBrush);
    HBRUSH fillBrush = CreateSolidBrush(fill);
    HPEN pen = edgeWidth > 0 ? CreatePen(PS_INSIDEFRAME, edgeWidth * k, edge) : nullptr;
    HGDIOBJ oldBrush = SelectObject(memory, fillBrush);
    HGDIOBJ oldPen = SelectObject(memory, pen ? (HGDIOBJ)pen : GetStockObject(NULL_PEN));
    int extra = pen ? 0 : 1;
    if (round) Ellipse(memory, 0, 0, width * k + extra, height * k + extra);
    else RoundRect(memory, 0, 0, width * k + extra, height * k + extra, radius * 2 * k, radius * 2 * k);
    SelectObject(memory, oldPen);
    SelectObject(memory, oldBrush);
    if (pen) DeleteObject(pen);
    DeleteObject(fillBrush);
    int oldMode = SetStretchBltMode(dc, HALFTONE);
    POINT origin;
    SetBrushOrgEx(dc, 0, 0, &origin);
    StretchBlt(dc, box.left, box.top, width, height, memory, 0, 0, width * k, height * k, SRCCOPY);
    SetBrushOrgEx(dc, origin.x, origin.y, nullptr);
    SetStretchBltMode(dc, oldMode);
    SelectObject(memory, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void Mark(HDC dc, RECT box, bool radio, bool checked, COLORREF fill, COLORREF edge, COLORREF ink, COLORREF back) {
    const int k = 4;
    int size = box.right - box.left;
    int big = size * k;
    if (size <= 0) return;
    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, big, big);
    HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
    RECT all = {0, 0, big, big};
    HBRUSH backBrush = CreateSolidBrush(back);
    FillRect(memory, &all, backBrush);
    DeleteObject(backBrush);
    HBRUSH fillBrush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_INSIDEFRAME, k, edge);
    HGDIOBJ oldPen = SelectObject(memory, pen);
    HGDIOBJ oldBrush = SelectObject(memory, fillBrush);
    if (radio) Ellipse(memory, 0, 0, big, big);
    else RoundRect(memory, 0, 0, big, big, big * 2 / 5, big * 2 / 5);
    if (checked) {
        if (radio) {
            HBRUSH dot = CreateSolidBrush(ink);
            SelectObject(memory, dot);
            SelectObject(memory, GetStockObject(NULL_PEN));
            int ring = big / 4;
            Ellipse(memory, ring, ring, big - ring + 1, big - ring + 1);
            SelectObject(memory, fillBrush);
            DeleteObject(dot);
        } else {
            LOGBRUSH tickBrush = {BS_SOLID, ink, 0};
            HPEN tick = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, big / 9, &tickBrush, 0, nullptr);
            SelectObject(memory, tick);
            POINT points[3] = {{big * 27 / 100, big * 52 / 100}, {big * 43 / 100, big * 68 / 100}, {big * 74 / 100, big * 35 / 100}};
            Polyline(memory, points, 3);
            SelectObject(memory, pen);
            DeleteObject(tick);
        }
    }
    SelectObject(memory, oldPen);
    SelectObject(memory, oldBrush);
    DeleteObject(pen);
    DeleteObject(fillBrush);
    int oldMode = SetStretchBltMode(dc, HALFTONE);
    POINT origin;
    SetBrushOrgEx(dc, 0, 0, &origin);
    StretchBlt(dc, box.left, box.top, size, size, memory, 0, 0, big, big, SRCCOPY);
    SetBrushOrgEx(dc, origin.x, origin.y, nullptr);
    SetStretchBltMode(dc, oldMode);
    SelectObject(memory, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void Rule(HDC dc, RECT rect, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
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
    if (set) {
        BOOL value = on;
        if (FAILED(set(window, 20, &value, sizeof(value)))) set(window, 19, &value, sizeof(value));
        const Palette& p = Colors();
        COLORREF caption = p.custom ? p.back : 0xFFFFFFFF;
        COLORREF text = p.custom ? p.text : 0xFFFFFFFF;
        set(window, 35, &caption, sizeof(caption));
        set(window, 36, &text, sizeof(text));
    }
    FreeLibrary(dwm);
}

void Subclass(HWND window, WNDPROC proc) {
    if (GetPropW(window, kOldProc)) return;
    SetPropW(window, kOldProc, (HANDLE)SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)proc));
}

LRESULT CallOld(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    WNDPROC old = (WNDPROC)GetPropW(window, kOldProc);
    if (message == WM_NCDESTROY) {
        RemovePropW(window, kPrimary);
        RemovePropW(window, kGlyph);
        RemovePropW(window, kPage);
        RemovePropW(window, kPageSize);
        if (old) {
            RemovePropW(window, kOldProc);
            SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)old);
        }
    }
    return old ? CallWindowProcW(old, window, message, wparam, lparam) : DefWindowProcW(window, message, wparam, lparam);
}

void Repaint(HWND window) {
    InvalidateRect(window, nullptr, FALSE);
    UpdateWindow(window);
}

bool FocusShown(HWND window) {
    return GetFocus() == window && !(SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS);
}

void PaintPush(HWND window, HDC dc, RECT client) {
    const Palette& p = Colors();
    LONG style = GetWindowLongW(window, GWL_STYLE);
    LRESULT state = SendMessageW(window, BM_GETSTATE, 0, 0);
    bool enabled = IsWindowEnabled(window) != FALSE;
    bool pushed = (state & BST_PUSHED) != 0;
    bool hot = (state & BST_HOT) != 0;
    bool primary = GetPropW(window, kPrimary) != nullptr;
    COLORREF fill = p.fill;
    COLORREF edge = p.border;
    COLORREF ink = p.text;
    if (!enabled) {
        fill = p.idle;
        edge = p.line;
        ink = p.disabled;
    } else if (primary) {
        fill = pushed ? p.accentPressed : hot ? p.accentHover : p.accent;
        edge = fill;
        ink = p.onAccent;
    } else {
        fill = pushed ? p.pressed : hot ? p.hover : p.fill;
        ink = pushed ? p.dim : p.text;
    }
    FillRect(dc, &client, BackBrush());
    bool focus = FocusShown(window);
    Shape(dc, client, Scale(window, 4), fill, focus ? p.text : edge, focus ? Scale(window, 2) : 1, p.back, false);
    wchar_t text[256] = L"";
    int length = GetWindowTextW(window, text, 256);
    wchar_t glyph = (wchar_t)(UINT_PTR)GetPropW(window, kGlyph);
    bool chevron = false;
    if (!glyph && length == 1 && (text[0] == L'<' || text[0] == L'>')) {
        glyph = text[0] == L'<' ? 0xE76B : 0xE76C;
        chevron = true;
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink);
    HFONT icons = glyph ? IconFont(Scale(window, chevron ? 10 : 14)) : nullptr;
    HICON icon = (style & BS_ICON) ? (HICON)SendMessageW(window, BM_GETIMAGE, IMAGE_ICON, 0) : nullptr;
    if (icons) {
        HGDIOBJ old = SelectObject(dc, icons);
        DrawTextW(dc, &glyph, 1, &client, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(icons);
    } else if (icon) {
        int size = GetSystemMetrics(SM_CXSMICON);
        int x = (client.right - client.left - size) / 2;
        int y = (client.bottom - client.top - size) / 2;
        DrawStateW(dc, nullptr, nullptr, (LPARAM)icon, 0, x, y, size, size, DST_ICON | (enabled ? DSS_NORMAL : DSS_DISABLED));
    } else {
        HGDIOBJ old = SelectObject(dc, (HFONT)SendMessageW(window, WM_GETFONT, 0, 0));
        UINT flags = DT_SINGLELINE | DT_CENTER | DT_VCENTER;
        if (SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL) flags |= DT_HIDEPREFIX;
        RECT inner = client;
        InflateRect(&inner, -Scale(window, 2), 0);
        DrawTextW(dc, text, length, &inner, flags);
        SelectObject(dc, old);
    }
}

void PaintCheck(HWND window, HDC dc, RECT client, bool radio) {
    const Palette& p = Colors();
    FillRect(dc, &client, BackBrush());
    LRESULT state = SendMessageW(window, BM_GETSTATE, 0, 0);
    bool enabled = IsWindowEnabled(window) != FALSE;
    bool checked = SendMessageW(window, BM_GETCHECK, 0, 0) == BST_CHECKED;
    bool hot = (state & BST_HOT) != 0;
    bool pushed = (state & BST_PUSHED) != 0;
    int size = Scale(window, 14);
    if (size > client.bottom - client.top) size = client.bottom - client.top;
    int top = (client.bottom - client.top - size) / 2;
    RECT glyph = {client.left, top, client.left + size, top + size};
    COLORREF fill = hot ? p.boxHover : p.box;
    COLORREF edge = enabled ? p.strong : p.disabled;
    COLORREF ink = p.onAccent;
    if (checked) {
        fill = !enabled ? p.disabled : pushed ? p.accentPressed : hot ? p.accentHover : p.accent;
        edge = fill;
        if (!enabled) ink = p.back;
    } else if (!enabled) {
        fill = p.back;
    }
    Mark(dc, glyph, radio, checked, fill, edge, ink, p.back);
    wchar_t text[256] = L"";
    int length = GetWindowTextW(window, text, 256);
    HGDIOBJ oldFont = SelectObject(dc, (HFONT)SendMessageW(window, WM_GETFONT, 0, 0));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, enabled ? p.text : p.disabled);
    UINT flags = DT_SINGLELINE | DT_VCENTER;
    if (SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL) flags |= DT_HIDEPREFIX;
    RECT label = {glyph.right + Scale(window, 4), client.top, client.right, client.bottom};
    DrawTextW(dc, text, length, &label, flags);
    if (FocusShown(window)) {
        RECT measure = label;
        DrawTextW(dc, text, length, &measure, flags | DT_CALCRECT);
        measure.top = label.top;
        measure.bottom = label.bottom;
        measure.left -= 1;
        measure.right += 1;
        SetTextColor(dc, p.text);
        SetBkColor(dc, p.back);
        DrawFocusRect(dc, &measure);
    }
    SelectObject(dc, oldFont);
}

void PaintGroup(HWND window, HDC dc) {
    const Palette& p = Colors();
    RECT client;
    GetClientRect(window, &client);
    wchar_t text[256] = L"";
    int length = GetWindowTextW(window, text, 256);
    HFONT font = WeightedFont((HFONT)SendMessageW(window, WM_GETFONT, 0, 0), FW_SEMIBOLD);
    HGDIOBJ oldFont = SelectObject(dc, font);
    TEXTMETRICW metrics = {};
    GetTextMetricsW(dc, &metrics);
    SIZE size = {0, 0};
    if (length) GetTextExtentPoint32W(dc, text, length, &size);
    RECT strip = {client.left, client.top, client.right, client.top + metrics.tmHeight};
    FillRect(dc, &strip, BackBrush());
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, IsWindowEnabled(window) ? p.text : p.disabled);
    DrawTextW(dc, text, length, &strip, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX | DT_END_ELLIPSIS);
    int middle = strip.top + metrics.tmHeight / 2 + 1;
    RECT line = {client.left + size.cx + (length ? Scale(window, 8) : 0), middle, client.right, middle + 1};
    if (line.right > line.left) Rule(dc, line, p.line);
    SelectObject(dc, oldFont);
    DeleteObject(font);
}

void PaintControl(HWND window, HDC dc) {
    RECT client;
    GetClientRect(window, &client);
    int type = GetWindowLongW(window, GWL_STYLE) & BS_TYPEMASK;
    if (type == BS_GROUPBOX) PaintGroup(window, dc);
    else if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON) PaintPush(window, dc, client);
    else PaintCheck(window, dc, client, type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON);
}

void PaintBuffered(HWND window, HDC target) {
    if ((GetWindowLongW(window, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX) {
        PaintGroup(window, target);
        return;
    }
    RECT client;
    GetClientRect(window, &client);
    HDC dc = nullptr;
    HPAINTBUFFER buffer = BeginBufferedPaint(target, &client, BPBF_COMPATIBLEBITMAP, nullptr, &dc);
    PaintControl(window, buffer ? dc : target);
    if (buffer) EndBufferedPaint(buffer, TRUE);
}

LRESULT CALLBACK ButtonProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCDESTROY || !Colors().custom) return CallOld(window, message, wparam, lparam);
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        PaintBuffered(window, dc);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_PRINTCLIENT:
        PaintControl(window, (HDC)wparam);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE:
    case WM_MOUSELEAVE: {
        LRESULT before = SendMessageW(window, BM_GETSTATE, 0, 0);
        LRESULT result = CallOld(window, message, wparam, lparam);
        if (SendMessageW(window, BM_GETSTATE, 0, 0) != before) Repaint(window);
        return result;
    }
    case BM_SETCHECK:
    case BM_SETSTATE:
    case BM_SETSTYLE:
    case BM_SETIMAGE:
    case BM_CLICK:
    case WM_ENABLE:
    case WM_SETTEXT:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_CAPTURECHANGED:
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_UPDATEUISTATE: {
        LRESULT result = CallOld(window, message, wparam, lparam);
        Repaint(window);
        return result;
    }
    }
    return CallOld(window, message, wparam, lparam);
}

bool Framed(HWND window) {
    return (GetWindowLongW(window, GWL_STYLE) & WS_BORDER) || (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_CLIENTEDGE);
}

void Border(HWND window, COLORREF edge, COLORREF bottom, COLORREF inner) {
    HDC dc = GetWindowDC(window);
    if (!dc) return;
    RECT rect;
    GetWindowRect(window, &rect);
    OffsetRect(&rect, -rect.left, -rect.top);
    HBRUSH brush = CreateSolidBrush(edge);
    FrameRect(dc, &rect, brush);
    DeleteObject(brush);
    if (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_CLIENTEDGE) {
        RECT ring = rect;
        InflateRect(&ring, -1, -1);
        HBRUSH fill = CreateSolidBrush(inner);
        FrameRect(dc, &ring, fill);
        DeleteObject(fill);
    }
    if (bottom != edge) {
        RECT line = {rect.left, rect.bottom - 1, rect.right, rect.bottom};
        Rule(dc, line, bottom);
    }
    ReleaseDC(window, dc);
}

LRESULT CALLBACK EditProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCPAINT && Colors().custom && Framed(window)) {
        LRESULT result = CallOld(window, message, wparam, lparam);
        const Palette& p = Colors();
        Border(window, p.border, IsWindowEnabled(window) ? p.strong : p.border, p.field);
        return result;
    }
    return CallOld(window, message, wparam, lparam);
}

void PaintProgress(HWND window, HDC dc) {
    const Palette& p = Colors();
    RECT client;
    GetClientRect(window, &client);
    FillRect(dc, &client, BackBrush());
    int low = (int)SendMessageW(window, PBM_GETRANGE, TRUE, 0);
    int high = (int)SendMessageW(window, PBM_GETRANGE, FALSE, 0);
    int position = (int)SendMessageW(window, PBM_GETPOS, 0, 0);
    int width = client.right - client.left;
    int middle = (client.top + client.bottom) / 2;
    int thick = Scale(window, 3);
    RECT track = {client.left, middle, client.right, middle + 1};
    Rule(dc, track, Blend(p.strong, p.back, 50));
    if (high > low && position > low) {
        int filled = MulDiv(position - low, width, high - low);
        if (filled > width) filled = width;
        if (filled < thick) filled = thick;
        RECT bar = {client.left, middle - thick / 2, client.left + filled, middle - thick / 2 + thick};
        Shape(dc, bar, thick / 2, p.accent, p.accent, 0, p.back, false);
    }
}

LRESULT CALLBACK ProgressProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCDESTROY || !Colors().custom) return CallOld(window, message, wparam, lparam);
    switch (message) {
    case WM_TIMER:
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC target = BeginPaint(window, &paint);
        RECT client;
        GetClientRect(window, &client);
        HDC dc = nullptr;
        HPAINTBUFFER buffer = BeginBufferedPaint(target, &client, BPBF_COMPATIBLEBITMAP, nullptr, &dc);
        PaintProgress(window, buffer ? dc : target);
        if (buffer) EndBufferedPaint(buffer, TRUE);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_PRINTCLIENT:
        PaintProgress(window, (HDC)wparam);
        return 0;
    case PBM_SETPOS:
    case PBM_DELTAPOS:
    case PBM_STEPIT:
    case PBM_SETRANGE:
    case PBM_SETRANGE32: {
        LRESULT result = CallOld(window, message, wparam, lparam);
        Repaint(window);
        return result;
    }
    }
    return CallOld(window, message, wparam, lparam);
}

LRESULT CALLBACK TabProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCDESTROY || !Colors().custom) return CallOld(window, message, wparam, lparam);
    if (message == WM_ERASEBKGND) return 1;
    if (message != WM_PAINT) return CallOld(window, message, wparam, lparam);
    const Palette& p = Colors();
    PAINTSTRUCT paint;
    HDC target = BeginPaint(window, &paint);
    RECT client;
    GetClientRect(window, &client);
    HDC dc = nullptr;
    HPAINTBUFFER buffer = BeginBufferedPaint(target, &client, BPBF_COMPATIBLEBITMAP, nullptr, &dc);
    if (!buffer) dc = target;
    FillRect(dc, &client, BackBrush());
    HGDIOBJ oldFont = SelectObject(dc, (HFONT)SendMessageW(window, WM_GETFONT, 0, 0));
    SetBkMode(dc, TRANSPARENT);
    int selected = TabCtrl_GetCurSel(window);
    int count = TabCtrl_GetItemCount(window);
    int bottom = client.top;
    int pill = Scale(window, 16);
    int thick = Scale(window, 3);
    for (int i = 0; i < count; ++i) {
        RECT item;
        TabCtrl_GetItemRect(window, i, &item);
        if (item.bottom > bottom) bottom = item.bottom;
        wchar_t text[128] = L"";
        TCITEMW tab = {};
        tab.mask = TCIF_TEXT;
        tab.pszText = text;
        tab.cchTextMax = 128;
        TabCtrl_GetItem(window, i, &tab);
        RECT label = item;
        label.bottom -= thick;
        SetTextColor(dc, i == selected ? p.text : p.dim);
        DrawTextW(dc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_HIDEPREFIX);
        if (i == selected) {
            int middle = (item.left + item.right) / 2;
            RECT bar = {middle - pill / 2, item.bottom - thick, middle - pill / 2 + pill, item.bottom};
            Shape(dc, bar, thick / 2, p.accent, p.accent, 0, p.back, false);
            if (GetFocus() == window && !(SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
                RECT measure = label;
                DrawTextW(dc, text, -1, &measure, DT_SINGLELINE | DT_HIDEPREFIX | DT_CALCRECT);
                int width = measure.right - measure.left;
                RECT focus = {middle - width / 2 - 2, label.top + 2, middle + width - width / 2 + 2, label.bottom - 1};
                SetTextColor(dc, p.text);
                SetBkColor(dc, p.back);
                DrawFocusRect(dc, &focus);
            }
        }
    }
    RECT rule = {client.left, bottom, client.right, bottom + 1};
    Rule(dc, rule, p.line);
    SelectObject(dc, oldFont);
    if (buffer) EndBufferedPaint(buffer, TRUE);
    EndPaint(window, &paint);
    return 0;
}

LRESULT CALLBACK ListProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    const Palette& p = Colors();
    if (message == WM_NCPAINT && p.custom && Framed(window)) {
        LRESULT result = CallOld(window, message, wparam, lparam);
        Border(window, p.border, p.border, ListView_GetBkColor(window));
        return result;
    }
    if (message == WM_NOTIFY && p.custom && p.dark) {
        NMHDR* header = (NMHDR*)lparam;
        if (header->hwndFrom == ListView_GetHeader(window) && header->code == NM_CUSTOMDRAW) {
            NMCUSTOMDRAW* draw = (NMCUSTOMDRAW*)lparam;
            if (draw->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (draw->dwDrawStage == CDDS_ITEMPREPAINT) {
                HBRUSH fill = CreateSolidBrush(p.fill);
                FillRect(draw->hdc, &draw->rc, fill);
                DeleteObject(fill);
                RECT rule = {draw->rc.right - 1, draw->rc.top + 4, draw->rc.right, draw->rc.bottom - 4};
                Rule(draw->hdc, rule, p.line);
                wchar_t text[128] = L"";
                HDITEMW item = {};
                item.mask = HDI_TEXT | HDI_FORMAT;
                item.pszText = text;
                item.cchTextMax = 128;
                Header_GetItem(header->hwndFrom, (int)draw->dwItemSpec, &item);
                RECT label = draw->rc;
                InflateRect(&label, -6, 0);
                SetBkMode(draw->hdc, TRANSPARENT);
                SetTextColor(draw->hdc, p.text);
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
                    HBRUSH arrowBrush = CreateSolidBrush(p.dim);
                    HGDIOBJ oldBrush = SelectObject(draw->hdc, arrowBrush);
                    HGDIOBJ oldPen = SelectObject(draw->hdc, GetStockObject(NULL_PEN));
                    Polygon(draw->hdc, arrow, 3);
                    SelectObject(draw->hdc, oldPen);
                    SelectObject(draw->hdc, oldBrush);
                    DeleteObject(arrowBrush);
                }
                return CDRF_SKIPDEFAULT;
            }
        }
    }
    return CallOld(window, message, wparam, lparam);
}

bool IsPage(HWND window) {
    wchar_t name[16] = L"";
    GetClassNameW(window, name, 16);
    return !lstrcmpW(name, L"#32770");
}

RECT ChildRect(HWND parent, HWND child) {
    RECT rect;
    GetWindowRect(child, &rect);
    MapWindowPoints(nullptr, parent, (POINT*)&rect, 2);
    return rect;
}

ULONG_PTR Pack(const RECT& rect) {
    return (ULONG_PTR)(WORD)rect.left | ((ULONG_PTR)(WORD)rect.top << 16) | ((ULONG_PTR)(WORD)(rect.right - rect.left) << 32) | ((ULONG_PTR)(WORD)(rect.bottom - rect.top) << 48);
}

RECT Unpack(ULONG_PTR packed) {
    RECT rect;
    rect.left = (short)(packed & 0xFFFF);
    rect.top = (short)((packed >> 16) & 0xFFFF);
    rect.right = rect.left + (short)((packed >> 32) & 0xFFFF);
    rect.bottom = rect.top + (short)((packed >> 48) & 0xFFFF);
    return rect;
}

void Fit(HWND sheet, int attempt) {
    HWND tab = PropSheet_GetTabControl(sheet);
    HWND current = PropSheet_GetCurrentPageHwnd(sheet);
    if (!tab || !current) {
        if (attempt < 5) PostMessageW(sheet, kFit, attempt + 1, 0);
        return;
    }
    HFONT font = (HFONT)SendMessageW(current, WM_GETFONT, 0, 0);
    for (HWND child = GetWindow(sheet, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (font && !IsPage(child)) SendMessageW(child, WM_SETFONT, (WPARAM)font, TRUE);
    }
    ULONG_PTR size = (ULONG_PTR)GetPropW(sheet, kPageSize);
    RECT want = {0, 0, (LONG)LOWORD(size), (LONG)HIWORD(size)};
    MapDialogRect(current, &want);
    RECT bounds = ChildRect(sheet, tab);
    RECT display = bounds;
    TabCtrl_AdjustRect(tab, FALSE, &display);
    int dx = want.right - (display.right - display.left);
    int dy = want.bottom - (display.bottom - display.top);
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;
    if (dx || dy) {
        for (HWND child = GetWindow(sheet, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            if (child == tab || IsPage(child)) continue;
            RECT rect = ChildRect(sheet, child);
            SetWindowPos(child, nullptr, rect.left + dx, rect.top + dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        SetWindowPos(tab, nullptr, 0, 0, bounds.right - bounds.left + dx, bounds.bottom - bounds.top + dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        RECT frame;
        GetWindowRect(sheet, &frame);
        SetWindowPos(sheet, nullptr, 0, 0, frame.right - frame.left + dx, frame.bottom - frame.top + dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        display.right += dx;
        display.bottom += dy;
    }
    SetPropW(sheet, kPage, (HANDLE)Pack(display));
    for (HWND child = GetWindow(sheet, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (IsPage(child)) SetWindowPos(child, nullptr, display.left, display.top, display.right - display.left, display.bottom - display.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    CenterWindow(sheet);
    RedrawWindow(sheet, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

void FitPage(HWND page, WINDOWPOS* pos) {
    if (!(GetWindowLongW(page, GWL_STYLE) & WS_CHILD)) return;
    ULONG_PTR packed = (ULONG_PTR)GetPropW(GetParent(page), kPage);
    if (!packed) return;
    RECT rect = Unpack(packed);
    if (!(pos->flags & SWP_NOMOVE)) {
        pos->x = rect.left;
        pos->y = rect.top;
    }
    if (!(pos->flags & SWP_NOSIZE)) {
        pos->cx = rect.right - rect.left;
        pos->cy = rect.bottom - rect.top;
    }
}

LRESULT CALLBACK SheetProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == kFit) {
        Fit(window, (int)wparam);
        return 0;
    }
    if (message != WM_NCDESTROY) {
        LRESULT dark = DarkMessage(window, message, wparam, lparam);
        if (dark) return dark;
    }
    return CallOld(window, message, wparam, lparam);
}

void Theme(HWND child) {
    const Palette& p = Colors();
    bool dark = p.custom && p.dark;
    wchar_t name[64] = L"";
    GetClassNameW(child, name, 64);
    LONG style = GetWindowLongW(child, GWL_STYLE);
    if (!lstrcmpiW(name, L"Button")) {
        int type = style & BS_TYPEMASK;
        bool push = type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON;
        if (!push && type != BS_CHECKBOX && type != BS_AUTOCHECKBOX && type != BS_RADIOBUTTON && type != BS_AUTORADIOBUTTON && type != BS_GROUPBOX) return;
        bool fresh = GetPropW(child, kOldProc) == nullptr;
        Subclass(child, ButtonProc);
        if (fresh && type == BS_DEFPUSHBUTTON) SetPropW(child, kPrimary, (HANDLE)1);
        if (push) {
            AllowDark(child, dark);
            SetWindowTheme(child, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
        }
    } else if (!lstrcmpiW(name, L"ComboBox") || !lstrcmpiW(name, L"Edit")) {
        AllowDark(child, dark);
        SetWindowTheme(child, dark ? L"DarkMode_CFD" : p.custom ? L"CFD" : nullptr, nullptr);
        if (!lstrcmpiW(name, L"Edit")) Subclass(child, EditProc);
        SetWindowPos(child, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    } else if (!lstrcmpiW(name, WC_LISTVIEWW)) {
        AllowDark(child, dark);
        SetWindowTheme(child, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        HWND header = ListView_GetHeader(child);
        if (header) {
            AllowDark(header, dark);
            SetWindowTheme(header, dark ? L"DarkMode_ItemsView" : p.custom ? L"ItemsView" : nullptr, nullptr);
        }
        COLORREF back = dark ? p.back : p.custom ? p.field : GetSysColor(COLOR_WINDOW);
        ListView_SetBkColor(child, back);
        ListView_SetTextBkColor(child, back);
        ListView_SetTextColor(child, p.custom ? p.text : GetSysColor(COLOR_WINDOWTEXT));
        Subclass(child, ListProc);
        SetWindowPos(child, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    } else if (!lstrcmpiW(name, WC_TABCONTROLW)) {
        Subclass(child, TabProc);
    } else if (!lstrcmpiW(name, PROGRESS_CLASSW)) {
        SetWindowTheme(child, p.custom ? L" " : nullptr, p.custom ? L" " : nullptr);
        Subclass(child, ProgressProc);
    }
}

void FitDropdown(HWND combo) {
    wchar_t name[16] = L"";
    GetClassNameW(combo, name, 16);
    if (lstrcmpiW(name, L"ComboBox")) return;
    int count = (int)SendMessageW(combo, CB_GETCOUNT, 0, 0);
    if (count <= 0) return;
    HDC dc = GetDC(combo);
    HGDIOBJ old = SelectObject(dc, (HFONT)SendMessageW(combo, WM_GETFONT, 0, 0));
    int widest = 0;
    for (int i = 0; i < count; ++i) {
        LRESULT length = SendMessageW(combo, CB_GETLBTEXTLEN, i, 0);
        if (length <= 0) continue;
        std::wstring text(length, L'\0');
        SendMessageW(combo, CB_GETLBTEXT, i, (LPARAM)&text[0]);
        SIZE size = {};
        GetTextExtentPoint32W(dc, text.c_str(), (int)length, &size);
        if (size.cx > widest) widest = size.cx;
    }
    SelectObject(dc, old);
    ReleaseDC(combo, dc);
    widest += Scale(combo, 12) + 2 * GetSystemMetrics(SM_CXEDGE);
    if (count > (int)SendMessageW(combo, CB_GETMINVISIBLE, 0, 0)) widest += GetSystemMetrics(SM_CXVSCROLL);
    RECT rect;
    GetWindowRect(combo, &rect);
    if (widest < rect.right - rect.left) widest = rect.right - rect.left;
    SendMessageW(combo, CB_SETDROPPEDWIDTH, widest, 0);
}

}

FARPROC ComctlProc(const char* name) {
    return Comctl(name);
}

bool DarkGroupDraw(HWND dialog, LPARAM lparam) {
    NMLVCUSTOMDRAW* draw = (NMLVCUSTOMDRAW*)lparam;
    const Palette& p = Colors();
    if (draw->nmcd.hdr.code != NM_CUSTOMDRAW || draw->nmcd.dwDrawStage != CDDS_PREPAINT || !p.custom || !p.dark) return false;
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
        SetTextColor(dc, p.accent);
        RECT label = rect;
        label.left += 8;
        DrawTextW(dc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_CALCRECT);
        label.top = rect.top;
        label.bottom = rect.bottom;
        DrawTextW(dc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
        int middle = (rect.top + rect.bottom) / 2;
        RECT rule = {label.right + 8, middle, rect.right - 24, middle + 1};
        if (rule.right > rule.left) Rule(dc, rule, p.line);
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
        HPEN pen = CreatePen(PS_SOLID, 1, p.dim);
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
    if (HighContrast()) return false;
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
    RefreshPalette();
    const Palette& p = Colors();
    bool dark = p.custom && p.dark;
    bool page = (GetWindowLongW(dialog, GWL_STYLE) & WS_CHILD) != 0;
    HWND top = page ? GetParent(dialog) : dialog;
    AllowDark(dialog, dark);
    DarkTitle(top, dark);
    if (page) EnableThemeDialogTexture(dialog, p.custom ? ETDT_DISABLE : ETDT_ENABLETAB);
    EnumChildWindows(dialog, [](HWND child, LPARAM) -> BOOL {
        Theme(child);
        return TRUE;
    }, 0);
    RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

void ApplyDarkSheet(HWND sheet) {
    Subclass(sheet, SheetProc);
    ApplyDark(sheet);
}

void FitSheet(HWND sheet, int width, int height) {
    SetPropW(sheet, kPageSize, (HANDLE)(ULONG_PTR)MAKELONG(width, height));
    Fit(sheet, 5);
    PostMessageW(sheet, kFit, 0, 0);
}

void SetButtonIcon(HWND dialog, int id, UINT icon) {
    HWND button = GetDlgItem(dialog, id);
    if (!button) return;
    SetPropW(button, kGlyph, (HANDLE)(UINT_PTR)IconGlyph(icon));
    SendMessageW(button, BM_SETIMAGE, IMAGE_ICON, (LPARAM)LoadUiIcon(icon, 16));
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
    case WM_SYSCOLORCHANGE:
        ApplyDark(dialog);
        return 0;
    case WM_WINDOWPOSCHANGING:
        FitPage(dialog, (WINDOWPOS*)lparam);
        return 0;
    case WM_COMMAND:
        if (HIWORD(wparam) == CBN_DROPDOWN && lparam) FitDropdown((HWND)lparam);
        return 0;
    }
    const Palette& p = Colors();
    if (!p.custom) return 0;
    switch (message) {
    case WM_ERASEBKGND:
        if (GetWindowLongW(dialog, GWL_STYLE) & WS_CHILD) {
            RECT client;
            GetClientRect(dialog, &client);
            FillRect((HDC)wparam, &client, BackBrush());
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, TRUE);
            return TRUE;
        }
        return 0;
    case WM_CTLCOLORDLG:
        return (INT_PTR)BackBrush();
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        wchar_t name[16] = L"";
        GetClassNameW((HWND)lparam, name, 16);
        if (!lstrcmpiW(name, L"Edit")) {
            SetTextColor((HDC)wparam, IsWindowEnabled((HWND)lparam) ? p.text : p.disabled);
            SetBkColor((HDC)wparam, p.field);
            return (INT_PTR)FieldBrush();
        }
        SetTextColor((HDC)wparam, IsWindowEnabled((HWND)lparam) ? p.text : p.disabled);
        SetBkColor((HDC)wparam, p.back);
        return (INT_PTR)BackBrush();
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        SetTextColor((HDC)wparam, p.text);
        SetBkColor((HDC)wparam, p.field);
        return (INT_PTR)FieldBrush();
    }
    return 0;
}

COLORREF AccentText(bool dark) {
    COLORREF accents[8];
    if (!ReadAccent(accents)) return dark ? RGB(96, 205, 255) : RGB(0, 95, 184);
    return dark ? accents[1] : accents[4];
}

COLORREF LinkColor() {
    const Palette& p = Colors();
    return p.custom ? p.link : GetSysColor(COLOR_HOTLIGHT);
}
