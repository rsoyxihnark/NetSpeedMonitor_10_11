#include "nsm.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <uxtheme.h>
#include <shlwapi.h>
#include <cstdio>

namespace {

const wchar_t kClass[] = L"NetSpeedMonitorBand";
const UINT kTimer = 1;
const UINT WM_APP_CLOSE = WM_APP + 1;
const UINT WM_APP_WELCOME = WM_APP + 2;
const int kFlushTicks = 60;

struct Pending {
    SYSTEMTIME day = {};
    std::wstring name;
    double sent = 0;
    double recv = 0;
    int ticks = 0;
};

Pending g_pending;

void Log() {
    Monitor& monitor = AppMonitor();
    if (!AppSettings().Int(TrafficEnable) || !monitor.Ready()) return;
    SYSTEMTIME now;
    GetLocalTime(&now);
    if (now.wDay != g_pending.day.wDay || now.wMonth != g_pending.day.wMonth || now.wYear != g_pending.day.wYear || monitor.Name() != g_pending.name) {
        FlushTraffic();
        g_pending.day = now;
        g_pending.name = monitor.Name();
    }
    g_pending.sent += monitor.DeltaSent();
    g_pending.recv += monitor.DeltaRecv();
    if (++g_pending.ticks >= kFlushTicks) FlushTraffic();
}

class Band;
Band* g_band = nullptr;

struct Layout {
    std::wstring label[2];
    std::wstring value[2];
    SIZE labelSize[2];
    SIZE valueSize;
    SIZE gap;
    SIZE total;
};

long Larger(long a, long b) {
    return a > b ? a : b;
}

std::wstring FormatValue(double rate) {
    Settings& settings = AppSettings();
    const Unit& unit = kUnits[settings.Int(CoreBitrate)];
    wchar_t text[64];
    swprintf(text, 64, L"%.*f", settings.Int(CorePrecision), rate * unit.factor);
    std::wstring out = text;
    if (settings.Int(LayoutBitrate)) out += std::wstring(L" ") + unit.name;
    return out;
}

std::wstring ValueTemplate() {
    Settings& settings = AppSettings();
    std::wstring out(settings.Int(LayoutValueWidth), L'0');
    if (settings.Int(CorePrecision) > 0) out += L"." + std::wstring(settings.Int(CorePrecision), L'0');
    if (settings.Int(LayoutBitrate)) out += std::wstring(L" ") + kUnits[settings.Int(CoreBitrate)].name;
    return out;
}

HBITMAP MenuBitmap(UINT icon) {
    int size = GetSystemMetrics(SM_CXSMICON);
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) return nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = SelectObject(dc, bitmap);
    RECT rect = {0, 0, size, size};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    BP_PAINTPARAMS params = {};
    params.cbSize = sizeof(params);
    params.dwFlags = BPPF_ERASE;
    params.pBlendFunction = &blend;
    HDC paint = nullptr;
    HPAINTBUFFER buffer = BeginBufferedPaint(dc, &rect, BPBF_DIB, &params, &paint);
    if (buffer) {
        DrawIconEx(paint, 0, 0, LoadUiIcon(icon, 16), size, size, 0, nullptr, DI_NORMAL);
        EndBufferedPaint(buffer, TRUE);
    }
    SelectObject(dc, old);
    DeleteDC(dc);
    return bitmap;
}

void SetMenuBitmap(HMENU menu, UINT command, UINT icon) {
    static HBITMAP bitmaps[2] = {};
    int slot = icon == 109 ? 0 : 1;
    if (!bitmaps[slot]) bitmaps[slot] = MenuBitmap(icon);
    if (!bitmaps[slot]) return;
    MENUITEMINFOW item = {};
    item.cbSize = sizeof(item);
    item.fMask = MIIM_BITMAP;
    item.hbmpItem = bitmaps[slot];
    SetMenuItemInfoW(menu, command, FALSE, &item);
}

HFONT CreateBandFont(HDC dc, bool grayscale = false) {
    Settings& settings = AppSettings();
    LOGFONTW font = {};
    GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(font), &font);
    lstrcpynW(font.lfFaceName, settings.Text(LayoutFont).c_str(), LF_FACESIZE);
    font.lfHeight = -MulDiv(settings.Int(LayoutSize), GetDeviceCaps(dc, LOGPIXELSY), 72);
    font.lfWidth = 0;
    font.lfWeight = settings.Int(LayoutBold) ? FW_BOLD : FW_NORMAL;
    static const BYTE quality[4] = {DEFAULT_QUALITY, ANTIALIASED_QUALITY, NONANTIALIASED_QUALITY, CLEARTYPE_QUALITY};
    font.lfQuality = quality[settings.Int(LayoutQuality)];
    if (grayscale && settings.Int(LayoutQuality) != 2) font.lfQuality = ANTIALIASED_QUALITY;
    return CreateFontIndirectW(&font);
}

class Band : public IDeskBand2, public IObjectWithSite, public IPersistStream, public IInputObject {
public:
    explicit Band(bool hostMode = false) : host(hostMode) { ModuleLock(); }
    virtual ~Band() {
        if (g_band == this) g_band = nullptr;
        if (site) site->Release();
        ModuleUnlock();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (riid == IID_IUnknown || riid == IID_IOleWindow || riid == IID_IDockingWindow || riid == IID_IDeskBand || riid == IID_IDeskBand2) *out = static_cast<IDeskBand2*>(this);
        else if (riid == IID_IObjectWithSite) *out = static_cast<IObjectWithSite*>(this);
        else if (riid == IID_IPersist || riid == IID_IPersistStream) *out = static_cast<IPersistStream*>(this);
        else if (riid == IID_IInputObject) *out = static_cast<IInputObject*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() override {
        LONG left = InterlockedDecrement(&refs);
        if (!left) delete this;
        return left;
    }

    STDMETHODIMP GetWindow(HWND* out) override {
        *out = window;
        return S_OK;
    }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }

    STDMETHODIMP ShowDW(BOOL show) override {
        if (window) ShowWindow(window, show ? SW_SHOW : SW_HIDE);
        return S_OK;
    }
    STDMETHODIMP CloseDW(DWORD) override {
        if (window) {
            ShowWindow(window, SW_HIDE);
            DestroyWindow(window);
            window = nullptr;
        }
        return S_OK;
    }
    STDMETHODIMP ResizeBorderDW(LPCRECT, IUnknown*, BOOL) override { return E_NOTIMPL; }

    STDMETHODIMP GetBandInfo(DWORD id, DWORD, DESKBANDINFO* info) override {
        bandId = id;
        if (!info) return E_INVALIDARG;
        SIZE size = Measure();
        if (info->dwMask & DBIM_MINSIZE) {
            info->ptMinSize.x = size.cx;
            info->ptMinSize.y = size.cy;
        }
        if (info->dwMask & DBIM_MAXSIZE) {
            info->ptMaxSize.x = -1;
            info->ptMaxSize.y = -1;
        }
        if (info->dwMask & DBIM_INTEGRAL) {
            info->ptIntegral.x = 1;
            info->ptIntegral.y = 1;
        }
        if (info->dwMask & DBIM_ACTUAL) {
            info->ptActual.x = size.cx;
            info->ptActual.y = size.cy;
        }
        info->dwMask &= ~(DBIM_TITLE | DBIM_BKCOLOR);
        if (info->dwMask & DBIM_MODEFLAGS) info->dwModeFlags = DBIMF_NORMAL | DBIMF_VARIABLEHEIGHT;
        return S_OK;
    }

    STDMETHODIMP CanRenderComposited(BOOL* out) override {
        *out = TRUE;
        return S_OK;
    }
    STDMETHODIMP SetCompositionState(BOOL enabled) override {
        composited = enabled;
        if (window) InvalidateRect(window, nullptr, TRUE);
        return S_OK;
    }
    STDMETHODIMP GetCompositionState(BOOL* out) override {
        *out = composited;
        return S_OK;
    }

    STDMETHODIMP SetSite(IUnknown* unknown) override {
        if (site) {
            site->Release();
            site = nullptr;
        }
        if (!unknown) {
            CloseDW(0);
            return S_OK;
        }
        IOleWindow* parentWindow = nullptr;
        HWND parent = nullptr;
        if (SUCCEEDED(unknown->QueryInterface(IID_IOleWindow, (void**)&parentWindow))) {
            parentWindow->GetWindow(&parent);
            parentWindow->Release();
        }
        if (!parent) return E_FAIL;
        unknown->QueryInterface(IID_IInputObjectSite, (void**)&site);
        if (!window) Create(parent);
        return window ? S_OK : E_FAIL;
    }
    STDMETHODIMP GetSite(REFIID riid, void** out) override {
        if (!site) {
            *out = nullptr;
            return E_FAIL;
        }
        return site->QueryInterface(riid, out);
    }

    STDMETHODIMP GetClassID(CLSID* out) override {
        *out = CLSID_NetSpeedMonitor;
        return S_OK;
    }
    STDMETHODIMP IsDirty() override { return S_FALSE; }
    STDMETHODIMP Load(IStream*) override { return S_OK; }
    STDMETHODIMP Save(IStream*, BOOL) override { return S_OK; }
    STDMETHODIMP GetSizeMax(ULARGE_INTEGER* out) override {
        out->QuadPart = 0;
        return S_OK;
    }

    STDMETHODIMP UIActivateIO(BOOL, MSG*) override { return S_OK; }
    STDMETHODIMP HasFocusIO() override { return S_FALSE; }
    STDMETHODIMP TranslateAcceleratorIO(MSG*) override { return S_FALSE; }

    void Refresh() {
        if (!window) return;
        if (host) {
            InvalidateRect(window, nullptr, FALSE);
            NotifyTaskbarHost();
            return;
        }
        SIZE size = Measure();
        if (size.cx != shown.cx || size.cy != shown.cy) {
            shown = size;
            IOleCommandTarget* target = nullptr;
            if (site && SUCCEEDED(site->QueryInterface(IID_IOleCommandTarget, (void**)&target))) {
                VARIANT id;
                id.vt = VT_I4;
                id.lVal = (LONG)bandId;
                target->Exec(&CGID_DeskBand, DBID_BANDINFOCHANGED, OLECMDEXECOPT_DODEFAULT, &id, nullptr);
                target->Release();
            }
        }
        InvalidateRect(window, nullptr, TRUE);
    }

    HWND Window() const { return window; }
    void HostCreate() { CreateHost(); }
    void HostDestroy() {
        if (window && IsWindow(window)) DestroyWindow(window);
        window = nullptr;
    }
    SIZE HostMeasure() { return Measure(); }

private:
    void CreateHost() {
        WNDCLASSW cls = {};
        cls.lpfnWndProc = WndProc;
        cls.hInstance = g_module;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = kClass;
        cls.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
        RegisterClassW(&cls);
        window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, kClass, L"NetSpeedMonitor", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, g_module, this);
        if (!window) return;
        g_band = this;
        AppMonitor().Sample();
        shown = Measure();
        SetTimer(window, kTimer, 500, nullptr);
        if (AppSettings().Int(DialogWelcome)) PostMessageW(window, WM_APP_WELCOME, 0, 0);
    }

    void Create(HWND parent) {
        WNDCLASSW cls = {};
        cls.lpfnWndProc = WndProc;
        cls.hInstance = g_module;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = kClass;
        cls.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
        RegisterClassW(&cls);
        window = CreateWindowExW(0, kClass, L"NetSpeedMonitor", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, parent, nullptr, g_module, this);
        if (!window) return;
        g_band = this;
        AppMonitor().Sample();
        shown = Measure();
        SetTimer(window, kTimer, 500, nullptr);
        if (AppSettings().Int(DialogWelcome)) PostMessageW(window, WM_APP_WELCOME, 0, 0);
    }

    Layout Compute(HDC dc) {
        Settings& settings = AppSettings();
        Layout out = {};
        bool swap = settings.Int(LayoutChangeOrder) == 1;
        out.label[0] = settings.Text(swap ? LayoutTextRecv : LayoutTextSent);
        out.label[1] = settings.Text(swap ? LayoutTextSent : LayoutTextRecv);
        bool on = settings.Int(CoreMonitoring) == 1 && AppMonitor().Ready();
        double first = swap ? AppMonitor().RecvRate() : AppMonitor().SentRate();
        double second = swap ? AppMonitor().SentRate() : AppMonitor().RecvRate();
        out.value[0] = on ? FormatValue(first) : L"---";
        out.value[1] = on ? FormatValue(second) : L"---";
        std::wstring sample = ValueTemplate();
        for (int i = 0; i < 2; ++i) GetTextExtentPoint32W(dc, out.label[i].c_str(), (int)out.label[i].size(), &out.labelSize[i]);
        GetTextExtentPoint32W(dc, sample.c_str(), (int)sample.size(), &out.valueSize);
        GetTextExtentPoint32W(dc, L" ", 1, &out.gap);
        for (int i = 0; i < 2; ++i) {
            SIZE size;
            GetTextExtentPoint32W(dc, out.value[i].c_str(), (int)out.value[i].size(), &size);
            if (size.cx > out.valueSize.cx) out.valueSize.cx = size.cx;
        }
        int lineHeight = Larger(out.valueSize.cy, Larger(out.labelSize[0].cy, out.labelSize[1].cy));
        if (settings.Int(LayoutAlignment) == 1) {
            out.total.cx = out.labelSize[0].cx + out.labelSize[1].cx + 2 * (out.gap.cx + out.valueSize.cx) + settings.Int(LayoutMarginHor);
            out.total.cy = lineHeight;
        } else {
            out.total.cx = Larger(out.labelSize[0].cx, out.labelSize[1].cx) + out.gap.cx + out.valueSize.cx;
            out.total.cy = 2 * lineHeight + settings.Int(LayoutMarginVer);
        }
        return out;
    }

    SIZE Measure() {
        HDC dc = GetDC(window);
        HFONT font = CreateBandFont(dc, host);
        HGDIOBJ old = SelectObject(dc, font);
        Layout layout = Compute(dc);
        SelectObject(dc, old);
        DeleteObject(font);
        ReleaseDC(window, dc);
        SIZE size = layout.total;
        size.cx = Larger(1, size.cx + AppSettings().Int(LayoutMargin));
        return size;
    }

    void Text(HDC dc, HTHEME theme, const std::wstring& text, RECT rect, UINT flags) {
        Settings& settings = AppSettings();
        flags |= DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER;
        if (theme) {
            DTTOPTS options = {};
            options.dwSize = sizeof(options);
            options.dwFlags = DTT_TEXTCOLOR | DTT_COMPOSITED | DTT_GLOWSIZE;
            options.crText = (COLORREF)settings.Int(LayoutColor);
            options.iGlowSize = settings.Int(LayoutGlow);
            DrawThemeTextEx(theme, dc, 0, 0, text.c_str(), -1, flags, &rect, &options);
        } else {
            SetTextColor(dc, (COLORREF)settings.Int(LayoutColor));
            SetBkMode(dc, TRANSPARENT);
            DrawTextExW(dc, (LPWSTR)text.c_str(), -1, &rect, flags, nullptr);
        }
    }

    void Paint(HDC target) {
        Settings& settings = AppSettings();
        RECT client;
        GetClientRect(window, &client);
        HTHEME theme = IsThemeActive() ? OpenThemeData(nullptr, L"BUTTON") : nullptr;
        HDC dc = nullptr;
        HPAINTBUFFER buffer = BeginBufferedPaint(target, &client, BPBF_TOPDOWNDIB, nullptr, &dc);
        if (!buffer) dc = target;
        if (theme) {
            BufferedPaintClear(buffer, nullptr);
            DrawThemeParentBackground(window, dc, &client);
        } else {
            FillRect(dc, &client, GetSysColorBrush(COLOR_3DFACE));
        }
        HFONT font = CreateBandFont(dc);
        HGDIOBJ old = SelectObject(dc, font);
        Layout layout = Compute(dc);
        int width = client.right - client.left;
        int height = client.bottom - client.top;
        int x = 0;
        int y = 0;
        if (settings.Int(LayoutPosHor) == 1) x = (width - layout.total.cx) / 2;
        else if (settings.Int(LayoutPosHor) == 2) x = width - layout.total.cx;
        if (settings.Int(LayoutPosVer) == 1) y = (height - layout.total.cy) / 2;
        else if (settings.Int(LayoutPosVer) == 2) y = height - layout.total.cy;
        int lineHeight = settings.Int(LayoutAlignment) == 1 ? layout.total.cy : (layout.total.cy - settings.Int(LayoutMarginVer)) / 2;
        if (settings.Int(LayoutAlignment) == 1) {
            int left = x;
            for (int i = 0; i < 2; ++i) {
                RECT label = {left, y, left + layout.labelSize[i].cx, y + lineHeight};
                Text(dc, theme, layout.label[i], label, DT_LEFT);
                left += layout.labelSize[i].cx + layout.gap.cx;
                RECT value = {left, y, left + layout.valueSize.cx, y + lineHeight};
                Text(dc, theme, layout.value[i], value, DT_RIGHT);
                left += layout.valueSize.cx + settings.Int(LayoutMarginHor);
            }
        } else {
            int labelWidth = Larger(layout.labelSize[0].cx, layout.labelSize[1].cx);
            for (int i = 0; i < 2; ++i) {
                int top = y + i * (lineHeight + settings.Int(LayoutMarginVer));
                RECT label = {x, top, x + labelWidth, top + lineHeight};
                Text(dc, theme, layout.label[i], label, DT_LEFT);
                RECT value = {x + labelWidth + layout.gap.cx, top, x + layout.total.cx, top + lineHeight};
                Text(dc, theme, layout.value[i], value, DT_RIGHT);
            }
        }
        SelectObject(dc, old);
        DeleteObject(font);
        if (buffer) EndBufferedPaint(buffer, TRUE);
        if (theme) CloseThemeData(theme);
    }

    void PaintLayered() {
        RECT client;
        GetClientRect(window, &client);
        int width = client.right - client.left;
        int height = client.bottom - client.top;
        if (width <= 0 || height <= 0) return;
        HDC screen = GetDC(nullptr);
        if (!screen) return;
        HDC dc = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);
        if (!dc) return;
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bitmap || !bits) {
            if (bitmap) DeleteObject(bitmap);
            DeleteDC(dc);
            return;
        }
        HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
        RECT full = {0, 0, width, height};
        FillRect(dc, &full, (HBRUSH)GetStockObject(BLACK_BRUSH));
        Settings& settings = AppSettings();
        HFONT font = CreateBandFont(dc, true);
        HGDIOBJ oldFont = SelectObject(dc, font);
        Layout layout = Compute(dc);
        int x = 0;
        int y = 0;
        if (settings.Int(LayoutPosHor) == 1) x = (width - layout.total.cx) / 2;
        else if (settings.Int(LayoutPosHor) == 2) x = width - layout.total.cx;
        if (settings.Int(LayoutPosVer) == 1) y = (height - layout.total.cy) / 2;
        else if (settings.Int(LayoutPosVer) == 2) y = height - layout.total.cy;
        int lineHeight = settings.Int(LayoutAlignment) == 1 ? layout.total.cy : (layout.total.cy - settings.Int(LayoutMarginVer)) / 2;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        auto draw = [&](const std::wstring& text, RECT rect, UINT flags) {
            flags |= DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER;
            DrawTextExW(dc, (LPWSTR)text.c_str(), -1, &rect, flags, nullptr);
        };
        if (settings.Int(LayoutAlignment) == 1) {
            int left = x;
            for (int i = 0; i < 2; ++i) {
                RECT label = {left, y, left + layout.labelSize[i].cx, y + lineHeight};
                draw(layout.label[i], label, DT_LEFT);
                left += layout.labelSize[i].cx + layout.gap.cx;
                RECT value = {left, y, left + layout.valueSize.cx, y + lineHeight};
                draw(layout.value[i], value, DT_RIGHT);
                left += layout.valueSize.cx + settings.Int(LayoutMarginHor);
            }
        } else {
            int labelWidth = Larger(layout.labelSize[0].cx, layout.labelSize[1].cx);
            for (int i = 0; i < 2; ++i) {
                int top = y + i * (lineHeight + settings.Int(LayoutMarginVer));
                RECT label = {x, top, x + labelWidth, top + lineHeight};
                draw(layout.label[i], label, DT_LEFT);
                RECT value = {x + labelWidth + layout.gap.cx, top, x + layout.total.cx, top + lineHeight};
                draw(layout.value[i], value, DT_RIGHT);
            }
        }
        SelectObject(dc, oldFont);
        DeleteObject(font);
        COLORREF color = (COLORREF)settings.Int(LayoutColor);
        BYTE red = GetRValue(color), green = GetGValue(color), blue = GetBValue(color);
        BYTE* pixels = (BYTE*)bits;
        int count = width * height;
        for (int i = 0; i < count; ++i) {
            BYTE r = pixels[i * 4 + 2], g = pixels[i * 4 + 1], b = pixels[i * 4];
            BYTE alpha = r > g ? (r > b ? r : b) : (g > b ? g : b);
            pixels[i * 4] = (BYTE)((blue * alpha) / 255);
            pixels[i * 4 + 1] = (BYTE)((green * alpha) / 255);
            pixels[i * 4 + 2] = (BYTE)((red * alpha) / 255);
            pixels[i * 4 + 3] = alpha ? alpha : 1;
        }
        BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        SIZE size = {width, height};
        POINT source = {0, 0};
        UpdateLayeredWindow(window, nullptr, nullptr, &size, dc, &source, 0, &blend, ULW_ALPHA);
        SelectObject(dc, oldBitmap);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }

    void ShowMenu() {
        HMENU menu = LoadUiMenu(129);
        if (!menu) return;
        HMENU popup = GetSubMenu(menu, 0);
        MENUINFO style = {};
        style.cbSize = sizeof(style);
        style.fMask = MIM_STYLE;
        GetMenuInfo(popup, &style);
        style.dwStyle |= MNS_CHECKORBMP;
        SetMenuInfo(popup, &style);
        SetMenuDefaultItem(popup, CmdInfo, FALSE);
        SetMenuBitmap(popup, CmdDataTraffic, 109);
        SetMenuBitmap(popup, CmdConnections, 101);
        bool on = AppSettings().Int(CoreMonitoring) == 1;
        CheckMenuItem(popup, on ? CmdMonitoringOn : CmdMonitoringOff, MF_BYCOMMAND | MF_CHECKED);
        if (AppSettings().Int(TrafficEnable) != 1) EnableMenuItem(popup, CmdDataTraffic, MF_BYCOMMAND | MF_GRAYED);
        POINT point;
        GetCursorPos(&point);
        HWND owner = host ? TaskbarMenuOwner() : nullptr;
        if (!owner) owner = window;
        if (host) {
            HWND foreground = GetForegroundWindow();
            DWORD foregroundThread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
            DWORD currentThread = GetCurrentThreadId();
            bool attached = foregroundThread && foregroundThread != currentThread && AttachThreadInput(foregroundThread, currentThread, TRUE);
            SetForegroundWindow(owner);
            if (attached) AttachThreadInput(foregroundThread, currentThread, FALSE);
        } else {
            SetForegroundWindow(owner);
        }
        int command = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, point.x, point.y, 0, owner, nullptr);
        PostMessageW(owner, WM_NULL, 0, 0);
        DestroyMenu(menu);
        if (command) RunCommand(window, command);
    }

    void Close() {
        if (host) {
            CloseTaskbarHost();
            return;
        }
        AddRef();
        ITrayDeskBand* tray = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TrayDeskBand, nullptr, CLSCTX_ALL, IID_ITrayDeskBand, (void**)&tray))) {
            tray->HideDeskBand(CLSID_NetSpeedMonitor);
            tray->Release();
        }
        Release();
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
        Band* band = (Band*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        switch (message) {
        case WM_NCCREATE:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)lparam)->lpCreateParams);
            break;
        case WM_TIMER:
            if (band && wparam == kTimer) {
                band->second = !band->second;
                if (band->second) {
                    AppMonitor().Sample();
                    Log();
                    band->Refresh();
                }
                if (AppSettings().Int(CoreMonitoring) == 1 && AppSettings().Int(TooltipEnable)) WatchUsage();
                UpdateTooltip();
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            if (band && band->host) InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case WM_PAINT: {
            PAINTSTRUCT paint;
            HDC dc = BeginPaint(hwnd, &paint);
            if (band) {
                if (band->host) band->PaintLayered();
                else band->Paint(dc);
            }
            EndPaint(hwnd, &paint);
            return 0;
        }
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
            if (band) band->Refresh();
            break;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT track = {sizeof(track), TME_HOVER | TME_LEAVE, hwnd, (DWORD)(AppSettings().Int(TooltipDelay) > 0 ? AppSettings().Int(TooltipDelay) : 1)};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSEHOVER:
            if (AppSettings().Int(TooltipEnable)) ShowTooltip(hwnd, true);
            return 0;
        case WM_MOUSELEAVE:
            ShowTooltip(hwnd, false);
            return 0;
        case WM_APP_WELCOME:
            ShowWelcome(nullptr);
            return 0;
        case WM_RBUTTONUP:
            ShowTooltip(hwnd, false);
            if (band) band->ShowMenu();
            return 0;
        case WM_LBUTTONDBLCLK:
            RunDoubleClick(hwnd);
            return 0;
        case WM_APP_CLOSE:
            if (band) band->Close();
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, kTimer);
            ShowTooltip(hwnd, false);
            FlushTraffic();
            if (band && band->window == hwnd) band->window = nullptr;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            break;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }

    LONG refs = 1;
    HWND window = nullptr;
    IInputObjectSite* site = nullptr;
    DWORD bandId = 0;
    BOOL composited = FALSE;
    SIZE shown = {};
    bool second = true;
    bool host = false;
};

class Factory : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *out = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override {
        ModuleLock();
        return 2;
    }
    STDMETHODIMP_(ULONG) Release() override {
        ModuleUnlock();
        return 1;
    }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** out) override {
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        InitControls();
        AppSettings().Load();
        Band* band = new Band();
        HRESULT result = band->QueryInterface(riid, out);
        band->Release();
        return result;
    }
    STDMETHODIMP LockServer(BOOL lock) override {
        if (lock) ModuleLock();
        else ModuleUnlock();
        return S_OK;
    }
};

Factory g_factory;

}

HRESULT GetBandFactory(REFIID riid, void** out) {
    return g_factory.QueryInterface(riid, out);
}

void FlushTraffic() {
    if (g_pending.ticks && (g_pending.sent > 0 || g_pending.recv > 0) && AppSettings().Int(TrafficEnable)) {
        AppDatabase().Add(g_pending.name, g_pending.day.wYear, g_pending.day.wMonth, g_pending.day.wDay, g_pending.sent, g_pending.recv, false);
    }
    g_pending.sent = g_pending.recv = 0;
    g_pending.ticks = 0;
}

void PendingTraffic(double& sent, double& recv) {
    sent = g_pending.sent;
    recv = g_pending.recv;
}

void RefreshBand() {
    if (g_band) g_band->Refresh();
}

void ResetSession() {
    AppMonitor().ResetSession();
    RefreshBand();
}

void CloseToolbar() {
    if (g_band && g_band->Window()) PostMessageW(g_band->Window(), WM_APP_CLOSE, 0, 0);
}

namespace {
Band* g_hostBand = nullptr;
}

HWND CreateTaskbarBand() {
    if (g_hostBand) return g_hostBand->Window();
    Band* band = new Band(true);
    band->HostCreate();
    if (!band->Window()) {
        band->Release();
        return nullptr;
    }
    g_hostBand = band;
    return band->Window();
}

void DestroyTaskbarBand() {
    Band* band = g_hostBand;
    g_hostBand = nullptr;
    if (!band) return;
    band->HostDestroy();
    band->Release();
}

HWND TaskbarBandWindow() {
    return g_hostBand ? g_hostBand->Window() : nullptr;
}

bool TaskbarHostMode() {
    return g_hostBand != nullptr;
}

SIZE MeasureTaskbarBand() {
    if (!g_hostBand) return SIZE{0, 0};
    return g_hostBand->HostMeasure();
}
