#include "nsm.h"
#include <cstdio>

namespace {

const wchar_t kClass[] = L"NetSpeedMonitorTooltip";
const int kPad = 8;
const int kGap = 16;
HWND g_tip = nullptr;
HWND g_band = nullptr;
bool g_rounded = false;

struct Content {
    std::wstring title;
    std::wstring rows[4][3];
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

void Build() {
    Settings& settings = AppSettings();
    Monitor& monitor = AppMonitor();
    Content content;
    content.title = monitor.Ready() ? L"NetSpeedMonitor  " + monitor.Name() : L"NetSpeedMonitor";
    int unit = settings.Int(TooltipUnit) ? 3 : 2;
    if (settings.Int(CoreMonitoring) != 1) {
        content.footer = Str(6207);
    } else if (!monitor.Ready()) {
        content.footer = Str(6208);
    } else {
        content.rows[0][1] = Str(6200);
        content.rows[0][2] = Str(6201);
        content.rowCount = 1;
        SYSTEMTIME now;
        GetLocalTime(&now);
        double pendingSent = 0;
        double pendingRecv = 0;
        PendingTraffic(pendingSent, pendingRecv);
        bool logging = settings.Int(TrafficEnable) == 1;
        if (logging) {
            double sent = 0;
            double recv = 0;
            if (AppDatabase().Totals(monitor.Name(), now.wYear, now.wMonth, now.wDay, sent, recv)) {
                content.rows[1][0] = Str(6203);
                content.rows[1][1] = FormatBytes(sent + pendingSent, unit);
                content.rows[1][2] = FormatBytes(recv + pendingRecv, unit);
                AppDatabase().Totals(monitor.Name(), now.wYear, now.wMonth, 0, sent, recv);
                content.rows[2][0] = Str(6202);
                content.rows[2][1] = FormatBytes(sent + pendingSent, unit);
                content.rows[2][2] = FormatBytes(recv + pendingRecv, unit);
                content.rowCount = 3;
            }
        }
        content.rows[content.rowCount][0] = Str(6204);
        content.rows[content.rowCount][1] = FormatBytes(monitor.SessionSent(), unit);
        content.rows[content.rowCount][2] = FormatBytes(monitor.SessionRecv(), unit);
        content.rowCount++;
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
    int column[3];
    int line;
    SIZE total;
};

Metrics Measure(HDC dc, HFONT normal, HFONT bold) {
    Metrics out = {};
    HGDIOBJ old = SelectObject(dc, bold);
    SIZE title = TextSize(dc, g_content.title);
    SelectObject(dc, normal);
    out.line = TextSize(dc, L"Ag").cy + 2;
    for (int c = 0; c < 3; ++c) {
        for (int r = 0; r < g_content.rowCount; ++r) {
            int width = TextSize(dc, g_content.rows[r][c]).cx;
            if (width > out.column[c]) out.column[c] = width;
        }
    }
    int table = out.column[0] + out.column[1] + out.column[2] + (g_content.rowCount ? 2 * kGap : 0);
    int width = title.cx;
    if (table > width) width = table;
    SIZE footer = TextSize(dc, g_content.footer);
    if (footer.cx > width) width = footer.cx;
    SelectObject(dc, old);
    out.total.cx = width + 2 * kPad;
    out.total.cy = 2 * kPad + out.line * (2 + g_content.rowCount) + (g_content.rowCount ? out.line / 2 : 0);
    return out;
}

void Paint(HWND hwnd, HDC dc) {
    RECT client;
    GetClientRect(hwnd, &client);
    bool dark = DarkMode();
    COLORREF back = dark ? RGB(43, 43, 43) : RGB(249, 249, 249);
    COLORREF text = dark ? RGB(240, 240, 240) : RGB(28, 28, 28);
    COLORREF dim = dark ? RGB(160, 160, 160) : RGB(110, 110, 110);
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
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old = SelectObject(dc, bold);
    SetTextColor(dc, text);
    int y = kPad;
    TextOutW(dc, kPad, y, g_content.title.c_str(), (int)g_content.title.size());
    y += metrics.line;
    SelectObject(dc, normal);
    if (g_content.rowCount) y += metrics.line / 2;
    for (int r = 0; r < g_content.rowCount; ++r) {
        int x = kPad;
        for (int c = 0; c < 3; ++c) {
            const std::wstring& cell = g_content.rows[r][c];
            SetTextColor(dc, r == 0 || c == 0 ? dim : text);
            int width = TextSize(dc, cell).cx;
            int left = c == 0 ? x : x + metrics.column[c] - width;
            TextOutW(dc, left, y, cell.c_str(), (int)cell.size());
            x += metrics.column[c] + kGap;
        }
        y += metrics.line;
    }
    SetTextColor(dc, dim);
    TextOutW(dc, kPad, y, g_content.footer.c_str(), (int)g_content.footer.size());
    SelectObject(dc, old);
    DeleteObject(normal);
    DeleteObject(bold);
}

void Place() {
    HDC dc = GetDC(g_tip);
    HFONT normal = TipFont(false);
    HFONT bold = TipFont(true);
    Metrics metrics = Measure(dc, normal, bold);
    DeleteObject(normal);
    DeleteObject(bold);
    ReleaseDC(g_tip, dc);
    RECT band;
    GetWindowRect(g_band, &band);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromRect(&band, MONITOR_DEFAULTTONEAREST), &info);
    RECT work = info.rcWork;
    POINT cursor;
    GetCursorPos(&cursor);
    int x = cursor.x - metrics.total.cx / 2;
    int y = band.top - metrics.total.cy - 8;
    if (band.top < (info.rcMonitor.top + info.rcMonitor.bottom) / 2) y = band.bottom + 8;
    if (x + metrics.total.cx > work.right) x = work.right - metrics.total.cx;
    if (x < work.left) x = work.left;
    if (y < info.rcMonitor.top) y = info.rcMonitor.top;
    SetWindowPos(g_tip, HWND_TOPMOST, x, y, metrics.total.cx, metrics.total.cy, SWP_NOACTIVATE);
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
    Place();
    ShowWindow(g_tip, SW_SHOWNOACTIVATE);
    InvalidateRect(g_tip, nullptr, TRUE);
}

void UpdateTooltip() {
    if (!g_tip || !IsWindowVisible(g_tip)) return;
    Build();
    Place();
    InvalidateRect(g_tip, nullptr, TRUE);
}
