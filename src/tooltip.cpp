#include "nsm.h"
#include <cstdio>
#include <cmath>

namespace {

const wchar_t kClass[] = L"NetSpeedMonitorTooltip";
HWND g_tip = nullptr;
HWND g_band = nullptr;
bool g_rounded = false;
POINT g_anchor = {0, 0};
SIZE g_shown = {0, 0};

const int kColumns = 5;

struct Content {
    std::wstring title;
    std::wstring rows[3][kColumns];
    int rowCount = 0;
    std::wstring footer;
};

Content g_content;

bool DarkMode() {
    DWORD light = 1;
    DWORD size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

COLORREF BorderColor(bool dark) {
    return dark ? RGB(70, 70, 70) : RGB(204, 204, 204);
}

COLORREF RuleColor(bool dark) {
    return dark ? RGB(62, 62, 62) : RGB(229, 229, 229);
}

HFONT TipFont(bool bold) {
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    LOGFONTW font = metrics.lfStatusFont;
    if (bold) font.lfWeight = FW_SEMIBOLD;
    return CreateFontIndirectW(&font);
}

std::wstring Uptime() {
    ULONGLONG seconds = GetTickCount64() / 1000;
    wchar_t text[128];
    std::wstring format = Str(6205);
    swprintf(text, 128, format.c_str(), (int)(seconds / 86400), (int)(seconds / 3600 % 24), (int)(seconds / 60 % 60), (int)(seconds % 60));
    return text;
}

std::wstring Rate(double bytes) {
    const Unit& unit = kUnits[AppSettings().Int(CoreBitrate)];
    wchar_t text[64];
    swprintf(text, 64, L"%.2f %ls", bytes * unit.factor, unit.name);
    return text;
}

std::wstring Amount(double bytes, bool giga) {
    wchar_t text[64];
    if (giga) swprintf(text, 64, L"%.2f", bytes / 1073741824.0);
    else swprintf(text, 64, L"%.0f", floor(bytes / 1048576.0));
    return text;
}

void Build() {
    Settings& settings = AppSettings();
    Monitor& monitor = AppMonitor();
    Content content;
    content.title = monitor.Ready() && !monitor.Name().empty() ? monitor.Name() : L"NetSpeedMonitor";
    bool giga = settings.Int(TooltipUnit) == 1;
    if (settings.Int(CoreMonitoring) != 1) {
        content.footer = Str(6207);
    } else if (!monitor.Ready()) {
        content.footer = Str(6208);
    } else {
        SYSTEMTIME now;
        GetLocalTime(&now);
        double pending[2] = {0, 0};
        PendingTraffic(pending[0], pending[1]);
        double month[2] = {0, 0};
        double today[2] = {0, 0};
        bool logging = settings.Int(TrafficEnable) == 1;
        bool stored = logging && AppDatabase().Totals(monitor.Name(), now.wYear, now.wMonth, 0, month[0], month[1]);
        stored = stored && AppDatabase().Totals(monitor.Name(), now.wYear, now.wMonth, now.wDay, today[0], today[1]);
        double rate[2] = {monitor.SentRate(), monitor.RecvRate()};
        double session[2] = {monitor.SessionSent(), monitor.SessionRecv()};
        content.rows[0][0] = giga ? L"GB" : L"MB";
        content.rows[0][2] = Str(6202);
        content.rows[0][3] = Str(6203);
        content.rows[0][4] = Str(6204);
        for (int r = 0; r < 2; ++r) {
            content.rows[r + 1][0] = Str(6200 + r);
            content.rows[r + 1][1] = Rate(rate[r]);
            content.rows[r + 1][2] = stored ? Amount(month[r] + pending[r], giga) : L"-";
            content.rows[r + 1][3] = stored ? Amount(today[r] + pending[r], giga) : L"-";
            content.rows[r + 1][4] = Amount(session[r], giga);
        }
        content.rowCount = 3;
        content.footer = logging && !AppDatabase().Ready() ? Str(6206) : Uptime();
    }
    g_content = content;
}

SIZE TextSize(HDC dc, const std::wstring& text) {
    SIZE size = {0, 0};
    GetTextExtentPoint32W(dc, text.c_str(), (int)text.size(), &size);
    return size;
}

struct Metrics {
    int padX;
    int padY;
    int gap;
    int space;
    int line;
    int column[kColumns];
    int content;
    SIZE total;
};

int Scale(HDC dc, int value) {
    return MulDiv(value, GetDeviceCaps(dc, LOGPIXELSY), 96);
}

Metrics Measure(HDC dc, HFONT normal, HFONT bold) {
    Metrics out = {};
    out.padX = Scale(dc, 10);
    out.padY = Scale(dc, 6);
    out.gap = Scale(dc, 14);
    out.space = Scale(dc, 4);
    HGDIOBJ old = SelectObject(dc, bold);
    int title = TextSize(dc, g_content.title).cx;
    SelectObject(dc, normal);
    TEXTMETRICW text = {};
    GetTextMetricsW(dc, &text);
    out.line = text.tmHeight + Scale(dc, 1);
    int table = 0;
    for (int c = 0; c < kColumns; ++c) {
        for (int r = 0; r < g_content.rowCount; ++r) {
            int width = TextSize(dc, g_content.rows[r][c]).cx;
            if (width > out.column[c]) out.column[c] = width;
        }
        table += out.column[c] + (c ? out.gap : 0);
    }
    if (!g_content.rowCount) table = 0;
    int footer = g_content.footer.empty() ? 0 : TextSize(dc, g_content.footer).cx;
    int cap = Scale(dc, 300);
    out.content = table > footer ? table : footer;
    int wanted = title < cap ? title : cap;
    if (wanted > out.content) out.content = wanted;
    SelectObject(dc, old);
    int height = out.padY + out.line;
    if (g_content.rowCount) height += 2 * out.space + 1 + out.line * g_content.rowCount;
    if (!g_content.footer.empty()) height += 2 * out.space + 1 + out.line;
    height += out.padY;
    out.total.cx = out.content + 2 * out.padX;
    out.total.cy = height;
    return out;
}

void Rule(HDC dc, int left, int right, int y, bool dark) {
    RECT line = {left, y, right, y + 1};
    HBRUSH brush = CreateSolidBrush(RuleColor(dark));
    FillRect(dc, &line, brush);
    DeleteObject(brush);
}

void Paint(HWND hwnd, HDC dc) {
    RECT client;
    GetClientRect(hwnd, &client);
    bool dark = DarkMode();
    COLORREF back = dark ? RGB(43, 43, 43) : RGB(249, 249, 249);
    COLORREF text = dark ? RGB(240, 240, 240) : RGB(26, 26, 26);
    COLORREF dim = dark ? RGB(170, 170, 170) : RGB(96, 96, 96);
    HBRUSH brush = CreateSolidBrush(back);
    FillRect(dc, &client, brush);
    DeleteObject(brush);
    if (!g_rounded) {
        HBRUSH edge = CreateSolidBrush(BorderColor(dark));
        FrameRect(dc, &client, edge);
        DeleteObject(edge);
    }
    HFONT normal = TipFont(false);
    HFONT bold = TipFont(true);
    Metrics metrics = Measure(dc, normal, bold);
    int left = metrics.padX;
    int right = client.right - metrics.padX;
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old = SelectObject(dc, bold);
    SetTextColor(dc, text);
    int y = metrics.padY;
    RECT title = {left, y, right, y + metrics.line};
    DrawTextW(dc, g_content.title.c_str(), (int)g_content.title.size(), &title, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    y += metrics.line;
    SelectObject(dc, normal);
    if (g_content.rowCount) {
        y += metrics.space;
        Rule(dc, left, right, y, dark);
        y += 1 + metrics.space;
        int edge[kColumns];
        edge[kColumns - 1] = right;
        for (int c = kColumns - 2; c > 0; --c) edge[c] = edge[c + 1] - metrics.column[c + 1] - metrics.gap;
        for (int r = 0; r < g_content.rowCount; ++r) {
            SetTextColor(dc, dim);
            RECT label = {left, y, left + metrics.column[0], y + metrics.line};
            DrawTextW(dc, g_content.rows[r][0].c_str(), -1, &label, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
            SetTextColor(dc, r == 0 ? dim : text);
            for (int c = 1; c < kColumns; ++c) {
                RECT cell = {edge[c] - metrics.column[c], y, edge[c], y + metrics.line};
                DrawTextW(dc, g_content.rows[r][c].c_str(), -1, &cell, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
            }
            y += metrics.line;
        }
    }
    if (!g_content.footer.empty()) {
        y += metrics.space;
        Rule(dc, left, right, y, dark);
        y += 1 + metrics.space;
        RECT footer = {left, y, right, y + metrics.line};
        SetTextColor(dc, dim);
        DrawTextW(dc, g_content.footer.c_str(), (int)g_content.footer.size(), &footer, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(dc, old);
    DeleteObject(normal);
    DeleteObject(bold);
}

void Place(bool anchor) {
    HDC dc = GetDC(g_tip);
    HFONT normal = TipFont(false);
    HFONT bold = TipFont(true);
    Metrics metrics = Measure(dc, normal, bold);
    int margin = Scale(dc, 8);
    DeleteObject(normal);
    DeleteObject(bold);
    ReleaseDC(g_tip, dc);
    if (anchor) {
        GetCursorPos(&g_anchor);
        g_shown = metrics.total;
    } else {
        if (metrics.total.cx > g_shown.cx) g_shown.cx = metrics.total.cx;
        if (metrics.total.cy > g_shown.cy) g_shown.cy = metrics.total.cy;
    }
    SIZE size = g_shown;
    RECT band;
    GetWindowRect(g_band, &band);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromRect(&band, MONITOR_DEFAULTTONEAREST), &info);
    RECT work = info.rcWork;
    int x = g_anchor.x - size.cx / 2;
    int y = band.top - size.cy - margin;
    if (band.top < (info.rcMonitor.top + info.rcMonitor.bottom) / 2) y = band.bottom + margin;
    if (x + size.cx > work.right - margin) x = work.right - margin - size.cx;
    if (x < work.left + margin) x = work.left + margin;
    if (y < info.rcMonitor.top) y = info.rcMonitor.top;
    SetWindowPos(g_tip, HWND_TOPMOST, x, y, size.cx, size.cy, SWP_NOACTIVATE);
}

LRESULT CALLBACK TipProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        Paint(hwnd, dc);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_DESTROY:
        g_tip = nullptr;
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

void RoundCorners(HWND hwnd) {
    g_rounded = false;
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    typedef HRESULT(WINAPI * SetAttribute)(HWND, DWORD, LPCVOID, DWORD);
    SetAttribute set = (SetAttribute)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    if (set) {
        DWORD round = 3;
        g_rounded = SUCCEEDED(set(hwnd, 33, &round, sizeof(round)));
        if (g_rounded) {
            COLORREF border = BorderColor(DarkMode());
            set(hwnd, 34, &border, sizeof(border));
        }
    }
    FreeLibrary(dwm);
}

}

std::wstring FormatBytes(double bytes, int unit) {
    static const wchar_t* names[4] = {L"Byte", L"KB", L"MB", L"GB"};
    if (unit < 0 || unit > 3) unit = 2;
    double value = bytes;
    for (int i = 0; i < unit; ++i) value /= 1024;
    wchar_t text[64];
    swprintf(text, 64, L"%.2f %ls", value, names[unit]);
    return text;
}

void ShowTooltip(HWND band, bool show) {
    if (!show) {
        if (g_tip) DestroyWindow(g_tip);
        return;
    }
    g_band = band;
    if (!g_tip) {
        WNDCLASSW cls = {};
        cls.lpfnWndProc = TipProc;
        cls.hInstance = g_module;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = kClass;
        cls.style = CS_DROPSHADOW;
        RegisterClassW(&cls);
        g_tip = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kClass, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g_module, nullptr);
        if (!g_tip) return;
        RoundCorners(g_tip);
    }
    Build();
    Place(true);
    ShowWindow(g_tip, SW_SHOWNOACTIVATE);
    InvalidateRect(g_tip, nullptr, TRUE);
}

void UpdateTooltip() {
    if (!g_tip || !IsWindowVisible(g_tip)) return;
    Build();
    Place(false);
    InvalidateRect(g_tip, nullptr, TRUE);
}
