#pragma once

#include <windows.h>
#include <string>
#include <vector>

extern HINSTANCE g_module;
extern const CLSID CLSID_NetSpeedMonitor;

void ModuleLock();
void ModuleUnlock();

enum SettingId {
    CoreLanguage,
    CoreMonitoring,
    CoreInterface,
    CoreBitrate,
    CorePrecision,
    CoreDoubleClick,
    DialogWelcome,
    DialogDonate,
    TrafficEnable,
    TrafficDatabase,
    TrafficGroup,
    TrafficUnit,
    TrafficCollapse,
    VersionAuto,
    VersionTimestamp,
    TooltipEnable,
    TooltipDelay,
    TooltipUnit,
    LayoutFont,
    LayoutSize,
    LayoutQuality,
    LayoutColor,
    LayoutGlow,
    LayoutBold,
    LayoutPosHor,
    LayoutPosVer,
    LayoutValueWidth,
    LayoutBitrate,
    LayoutChangeOrder,
    LayoutAlignment,
    LayoutTextSent,
    LayoutTextRecv,
    LayoutMargin,
    LayoutMarginHor,
    LayoutMarginVer,
    ConnectionsTcp,
    ConnectionsUdp,
    ConnectionsHostnames,
    ConnectionsUnconnected,
    ConnectionsRefresh,
    SettingCount
};

class Settings {
public:
    void Load();
    void Save() const;
    void Reset();
    int Int(SettingId id) const { return values[id]; }
    const std::wstring& Text(SettingId id) const { return texts[id]; }
    void SetInt(SettingId id, int value);
    void SetText(SettingId id, const std::wstring& value);
    std::wstring Folder() const;

private:
    void Defaults(bool all);
    int values[SettingCount] = {};
    std::wstring texts[SettingCount];
};

Settings& AppSettings();

LANGID UiLanguage();
std::wstring Str(UINT id);
std::wstring Message(UINT id);
const DLGTEMPLATE* DialogTemplate(UINT id);
HMENU LoadUiMenu(UINT id);
HICON LoadUiIcon(UINT id, int size);
int ShowMessage(HWND owner, UINT id, UINT flags);

struct Adapter {
    DWORD index;
    std::wstring name;
};

std::vector<Adapter> ListAdapters();

class Monitor {
public:
    bool Sample();
    void ResetSession();
    bool Ready() const { return ready; }
    double SentRate() const { return sentRate; }
    double RecvRate() const { return recvRate; }
    double SessionSent() const { return sessionSent; }
    double SessionRecv() const { return sessionRecv; }

private:
    bool Find(DWORD& index);
    std::wstring name;
    DWORD index = 0;
    bool ready = false;
    ULONG64 lastSent = 0;
    ULONG64 lastRecv = 0;
    ULONGLONG lastTick = 0;
    double sentRate = 0;
    double recvRate = 0;
    double sessionSent = 0;
    double sessionRecv = 0;
};

struct Unit {
    const wchar_t* name;
    double factor;
};

extern const Unit kUnits[10];

enum Command {
    CmdInfo = 8001,
    CmdMonitoringOn = 8002,
    CmdMonitoringOff = 8003,
    CmdDataTraffic = 8004,
    CmdConnections = 8005,
    CmdConfiguration = 8006,
    CmdNetworkConnections = 8007,
    CmdNetworkExplorer = 8008,
    CmdResetSession = 8009,
    CmdImport = 8010,
    CmdExport = 8011,
    CmdWebsite = 8012,
    CmdDocumentation = 8013,
    CmdClose = 8015
};

void RunCommand(HWND owner, int command);
void RunDoubleClick(HWND owner);
void RefreshBand();
void ResetSession();
void CloseToolbar();
void ShowInfo(HWND owner);
void ShowConfiguration(HWND owner);
void OpenUrl(const wchar_t* com, const wchar_t* de);
void PrepareLinks(HWND dialog, const int* ids, int count);
INT_PTR LinkMessage(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam);
COLORREF DefaultTextColor();

extern const wchar_t kWebsiteCom[];
extern const wchar_t kWebsiteDe[];
extern const wchar_t kDocsCom[];
extern const wchar_t kDocsDe[];
extern const wchar_t kNotesCom[];
extern const wchar_t kNotesDe[];
