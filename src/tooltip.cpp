#include "nsm.h"
#include <cstdio>
#include <cmath>
#include <algorithm>

namespace {

const wchar_t kClass[] = L"NetSpeedMonitorTooltip";
HWND g_tip = nullptr;
HWND g_band = nullptr;
bool g_rounded = false;
POINT g_anchor = {0, 0};
SIZE g_shown = {0, 0};

struct Content {
    std::wstring title;
    bool live = false;
    std::wstring arrow[2];
    std::wstring speed[2];
    std::wstring unit;
    std::wstring label[2];
    std::wstring head[3];
    std::wstring cells[2][3];
    std::wstring process[3];
    std::wstring processRate[3];
    int processes = 0;
    std::wstring footer;
};

Content g_content;

bool DarkMode() {
    DWORD light = 1;
    DWORD size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

COLORREF BorderColor(bool dark) {
    return dark ? RGB(70, 70, 70) : RGB(204, 204, 204);
}

COLORREF RuleColor(bool dark) {
    return dark ? RGB(64, 64, 64) : RGB(229, 229, 229);
}

HFONT TipFont(int weight, int percent) {
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    LOGFONTW font = metrics.lfStatusFont;
    font.lfWeight = weight;
    font.lfHeight = MulDiv(font.lfHeight, percent, 100);
    return CreateFontIndirectW(&font);
}

struct Fonts {
    HFONT normal = TipFont(FW_NORMAL, 100);
    HFONT bold = TipFont(FW_SEMIBOLD, 100);
    HFONT big = TipFont(FW_SEMIBOLD, 170);
    ~Fonts() {
        DeleteObject(normal);
        DeleteObject(bold);
        DeleteObject(big);
    }
};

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
    swprintf(text, 64, L"%.2f", bytes * unit.factor);
    return text;
}

std::wstring Amount(double bytes, bool giga) {
    wchar_t text[64];
    if (giga) swprintf(text, 64, L"%.2f GB", bytes / 1073741824.0);
    else swprintf(text, 64, L"%.0f MB", floor(bytes / 1048576.0));
    return text;
}

void TopProcesses(Content& content) {
    std::vector<ProcessUsage> usage;
    if (!ReadUsage(usage)) return;
    std::vector<std::pair<double, std::wstring>> totals;
    for (const ProcessUsage& row : usage) {
        double rate = row.sent + row.recv;
        if (rate <= 0) continue;
        std::wstring name = ProcessName(row.pid);
        bool merged = false;
        for (auto& total : totals) {
            if (lstrcmpiW(total.second.c_str(), name.c_str())) continue;
            total.first += rate;
            merged = true;
            break;
        }
        if (!merged) totals.emplace_back(rate, name);
    }
    int shown = totals.size() < 3 ? (int)totals.size() : 3;
    std::partial_sort(totals.begin(), totals.begin() + shown, totals.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (int i = 0; i < shown; ++i) {
        content.process[i] = totals[i].second;
        content.processRate[i] = Rate(totals[i].first) + L" " + content.unit;
    }
    content.processes = shown;
}

std::wstring Label(UINT id) {
    std::wstring text = Str(id);
    while (!text.empty() && (text.back() == L':' || text.back() == L' ')) text.pop_back();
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
        bool swap = settings.Int(LayoutChangeOrder) == 1;
        content.live = true;
        content.unit = kUnits[settings.Int(CoreBitrate)].name;
        content.head[0] = Str(6202);
        content.head[1] = Str(6203);
        content.head[2] = Str(6204);
        for (int i = 0; i < 2; ++i) {
            int r = (i == 0) == swap ? 1 : 0;
            content.arrow[i] = r ? L"\x2193" : L"\x2191";
            content.label[i] = Label(6200 + r);
            content.speed[i] = Rate(rate[r]);
            content.cells[i][0] = stored ? Amount(month[r] + pending[r], giga) : L"-";
            content.cells[i][1] = stored ? Amount(today[r] + pending[r], giga) : L"-";
            content.cells[i][2] = Amount(session[r], giga);
        }
        TopProcesses(content);
        content.footer = logging && !AppDatabase().Ready() ? Str(6206) : Uptime();
    }
    g_content = content;
}

SIZE TextSize(HDC dc, const std::wstring& text) {
    SIZE size = {0, 0};
    GetTextExtentPoint32W(dc, text.c_str(), (int)text.size(), &size);
    return size;
}

int Scale(HDC dc, int value) {
    return MulDiv(value, GetDeviceCaps(dc, LOGPIXELSY), 96);
}

struct Metrics {
    int padX;
    int padY;
    int gap;
    int space;
    int section;
    int line;
    int bigLine;
    int bigAscent;
    int smallAscent;
    int arrowGap;
    int speedNumber[2];
    int speedWidth[2];
    int unitWidth;
    int arrowWidth;
    int labelWidth;
    int processName;
    int processRate;
    int column[3];
    int content;
    SIZE total;
};

int Larger(int a, int b) {
    return a > b ? a : b;
}

int SpeedStart(const Metrics& metrics) {
    int start = Larger(metrics.speedWidth[0] + 3 * metrics.gap, metrics.content / 2);
    if (start + metrics.speedWidth[1] > metrics.content) start = metrics.content - metrics.speedWidth[1];
    return start;
}

Metrics Measure(HDC dc, const Fonts& fonts) {
    Metrics out = {};
    out.padX = Scale(dc, 14);
    out.padY = Scale(dc, 10);
    out.gap = Scale(dc, 12);
    out.space = Scale(dc, 3);
    out.section = Scale(dc, 8);
    out.arrowGap = Scale(dc, 4);
    HGDIOBJ old = SelectObject(dc, fonts.bold);
    int title = TextSize(dc, g_content.title).cx;
    SelectObject(dc, fonts.normal);
    TEXTMETRICW text = {};
    GetTextMetricsW(dc, &text);
    out.line = text.tmHeight + out.space;
    out.smallAscent = text.tmAscent;
    int footer = g_content.footer.empty() ? 0 : TextSize(dc, g_content.footer).cx;
    int table = 0;
    int speeds = 0;
    if (g_content.live) {
        out.unitWidth = TextSize(dc, L" " + g_content.unit).cx;
        out.arrowWidth = TextSize(dc, L"\x2193").cx;
        for (int i = 0; i < 2; ++i) out.labelWidth = Larger(out.labelWidth, out.arrowWidth + out.arrowGap + TextSize(dc, g_content.label[i]).cx);
        for (int c = 0; c < 3; ++c) {
            out.column[c] = TextSize(dc, g_content.head[c]).cx;
            for (int r = 0; r < 2; ++r) out.column[c] = Larger(out.column[c], TextSize(dc, g_content.cells[r][c]).cx);
            table += out.gap + out.column[c];
        }
        table += out.labelWidth + out.gap;
        for (int i = 0; i < g_content.processes; ++i) {
            out.processName = Larger(out.processName, TextSize(dc, g_content.process[i]).cx);
            out.processRate = Larger(out.processRate, TextSize(dc, g_content.processRate[i]).cx);
        }
        if (out.processName > Scale(dc, 200)) out.processName = Scale(dc, 200);
        table = Larger(table, out.processName + 3 * out.gap + out.processRate);
        SelectObject(dc, fonts.big);
        GetTextMetricsW(dc, &text);
        out.bigLine = text.tmHeight;
        out.bigAscent = text.tmAscent;
        int bigArrow = TextSize(dc, L"\x2193").cx;
        for (int i = 0; i < 2; ++i) {
            out.speedNumber[i] = TextSize(dc, g_content.speed[i]).cx;
            out.speedWidth[i] = bigArrow + out.arrowGap + out.speedNumber[i] + out.unitWidth;
        }
        speeds = out.speedWidth[0] + 3 * out.gap + out.speedWidth[1];
    }
    SelectObject(dc, old);
    int cap = Scale(dc, 320);
    out.content = Larger(Larger(table, speeds), footer);
    out.content = Larger(out.content, title < cap ? title : cap);
    int height = out.padY + out.line;
    if (g_content.live) height += out.section + out.bigLine + 2 * out.section + 1 + out.line * 3;
    if (g_content.processes) height += out.line * g_content.processes + 2 * out.section - out.space + 1;
    if (!g_content.footer.empty()) height += 2 * out.section + 1 + out.line;
    height += out.padY - out.space;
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

void Text(HDC dc, const std::wstring& text, int x, int baseline) {
    ExtTextOutW(dc, x, baseline, 0, nullptr, text.c_str(), (UINT)text.size(), nullptr);
}

void Paint(HWND hwnd, HDC dc) {
    RECT client;
    GetClientRect(hwnd, &client);
    bool dark = DarkMode();
    COLORREF back = dark ? RGB(44, 44, 44) : RGB(249, 249, 249);
    COLORREF text = dark ? RGB(255, 255, 255) : RGB(26, 26, 26);
    COLORREF dim = dark ? RGB(190, 190, 190) : RGB(96, 96, 96);
    COLORREF accent = AccentText(dark);
    HBRUSH brush = CreateSolidBrush(back);
    FillRect(dc, &client, brush);
    DeleteObject(brush);
    if (!g_rounded) {
        HBRUSH edge = CreateSolidBrush(BorderColor(dark));
        FrameRect(dc, &client, edge);
        DeleteObject(edge);
    }
    Fonts fonts;
    Metrics metrics = Measure(dc, fonts);
    int left = metrics.padX;
    int right = client.right - metrics.padX;
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old = SelectObject(dc, fonts.bold);
    SetTextColor(dc, text);
    int y = metrics.padY;
    RECT title = {left, y, right, y + metrics.line};
    DrawTextW(dc, g_content.title.c_str(), (int)g_content.title.size(), &title, DT_SINGLELINE | DT_TOP | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    y += metrics.line;
    UINT align = SetTextAlign(dc, TA_LEFT | TA_BASELINE | TA_NOUPDATECP);
    if (g_content.live) {
        y += metrics.section;
        int baseline = y + metrics.bigAscent;
        int start[2] = {left, left + SpeedStart(metrics)};
        for (int i = 0; i < 2; ++i) {
            int x = start[i];
            SelectObject(dc, fonts.big);
            SetTextColor(dc, accent);
            Text(dc, g_content.arrow[i], x, baseline);
            x += TextSize(dc, g_content.arrow[i]).cx + metrics.arrowGap;
            SetTextColor(dc, text);
            Text(dc, g_content.speed[i], x, baseline);
            x += metrics.speedNumber[i];
            SelectObject(dc, fonts.normal);
            SetTextColor(dc, dim);
            Text(dc, L" " + g_content.unit, x, baseline);
        }
        y += metrics.bigLine + metrics.section;
        Rule(dc, left, right, y, dark);
        y += 1 + metrics.section;
        SelectObject(dc, fonts.normal);
        if (g_content.processes) {
            SetTextAlign(dc, TA_LEFT | TA_TOP | TA_NOUPDATECP);
            SetTextColor(dc, text);
            for (int i = 0; i < g_content.processes; ++i) {
                RECT name = {left, y, right - metrics.processRate - 3 * metrics.gap, y + metrics.line};
                DrawTextW(dc, g_content.process[i].c_str(), (int)g_content.process[i].size(), &name, DT_SINGLELINE | DT_TOP | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
                SetTextAlign(dc, TA_RIGHT | TA_BASELINE | TA_NOUPDATECP);
                Text(dc, g_content.processRate[i], right, y + metrics.smallAscent);
                SetTextAlign(dc, TA_LEFT | TA_TOP | TA_NOUPDATECP);
                y += metrics.line;
            }
            y += metrics.section - metrics.space;
            Rule(dc, left, right, y, dark);
            y += 1 + metrics.section;
        }
        int edge[3];
        edge[2] = right;
        for (int c = 1; c >= 0; --c) edge[c] = edge[c + 1] - metrics.column[c + 1] - metrics.gap;
        SetTextAlign(dc, TA_RIGHT | TA_BASELINE | TA_NOUPDATECP);
        SetTextColor(dc, dim);
        for (int c = 0; c < 3; ++c) Text(dc, g_content.head[c], edge[c], y + metrics.smallAscent);
        y += metrics.line;
        for (int r = 0; r < 2; ++r) {
            int baseline = y + metrics.smallAscent;
            SetTextAlign(dc, TA_LEFT | TA_BASELINE | TA_NOUPDATECP);
            SetTextColor(dc, accent);
            Text(dc, g_content.arrow[r], left, baseline);
            SetTextColor(dc, dim);
            Text(dc, g_content.label[r], left + metrics.arrowWidth + metrics.arrowGap, baseline);
            SetTextAlign(dc, TA_RIGHT | TA_BASELINE | TA_NOUPDATECP);
            SetTextColor(dc, text);
            for (int c = 0; c < 3; ++c) Text(dc, g_content.cells[r][c], edge[c], baseline);
            y += metrics.line;
        }
    }
    SetTextAlign(dc, align);
    if (!g_content.footer.empty()) {
        y += metrics.section - metrics.space;
        Rule(dc, left, right, y, dark);
        y += 1 + metrics.section;
        SelectObject(dc, fonts.normal);
        RECT footer = {left, y, right, y + metrics.line};
        SetTextColor(dc, dim);
        DrawTextW(dc, g_content.footer.c_str(), (int)g_content.footer.size(), &footer, DT_SINGLELINE | DT_TOP | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(dc, old);
}

void Place(bool anchor) {
    HDC dc = GetDC(g_tip);
    Metrics metrics;
    {
        Fonts fonts;
        metrics = Measure(dc, fonts);
    }
    int margin = Scale(dc, 8);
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
