#pragma once

#include <windows.h>
#include <string>
#include <vector>

extern HINSTANCE g_module;
extern const CLSID CLSID_NetSpeedMonitor;

void ModuleLock();
void ModuleUnlock();

enum SettingId {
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

std::wstring Str(UINT id);
std::wstring Message(UINT id);
const DLGTEMPLATE* DialogTemplate(UINT id);
HMENU LoadUiMenu(UINT id);
HICON LoadUiIcon(UINT id, int size);
int ShowMessage(HWND owner, UINT id, UINT flags);
void CenterWindow(HWND window);

struct Adapter {
    DWORD index;
    std::wstring name;
};

std::vector<Adapter> ListAdapters();

struct TrafficRow {
    std::wstring name;
    int year;
    int month;
    int day;
    double sent;
    double recv;
};

class Database {
public:
    bool Open();
    void Close();
    bool Ready() const { return db != nullptr; }
    std::wstring Status() const { return status; }
    bool Add(const std::wstring& name, int year, int month, int day, double sent, double recv, bool replace);
    bool Totals(const std::wstring& name, int year, int month, int day, double& sent, double& recv);
    std::vector<TrafficRow> Rows(const std::wstring& name, bool byMonth);
    std::vector<TrafficRow> AllRows();
    bool Clear();
    bool Begin();
    bool Commit();

private:
    bool Exec(const char* sql);
    int InterfaceId(const std::wstring& name, bool create);
    struct sqlite3* db = nullptr;
    std::wstring path;
    std::wstring status;
};

Database& AppDatabase();
void FlushTraffic();
void PendingTraffic(double& sent, double& recv);

class Monitor {
public:
    bool Sample();
    void ResetSession();
    bool Ready() const { return ready; }
    double SentRate() const { return sentRate; }
    double RecvRate() const { return recvRate; }
    double SessionSent() const { return sessionSent; }
    double SessionRecv() const { return sessionRecv; }
    double DeltaSent() const { return deltaSent; }
    double DeltaRecv() const { return deltaRecv; }
    const std::wstring& Name() const { return name; }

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
    double deltaSent = 0;
    double deltaRecv = 0;
};

Monitor& AppMonitor();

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
HWND CreateTaskbarBand();
void DestroyTaskbarBand();
HWND TaskbarBandWindow();
SIZE MeasureTaskbarBand();
void NotifyTaskbarHost();
void CloseTaskbarHost();
HRESULT ShowTaskbarHost();
HRESULT HideTaskbarHost();
HRESULT RefreshTaskbarHost();
HWND TaskbarMenuOwner();
extern "C" int WINAPI DllRunTaskbarHost(HINSTANCE instance);
void ForgetCloseQuestion();
void ShowInfo(HWND owner);
void ShowConfiguration(HWND owner);
void ShowTraffic(HWND owner);
void ShowConnections(HWND owner);
void ShowImport(HWND owner);
void ShowExport(HWND owner);
void ShowWelcome(HWND owner);
bool ClearDatabase(HWND owner);
struct ProcessUsage {
    DWORD pid;
    double rate;
};

bool ReadUsage(std::vector<ProcessUsage>& out);
void DescribeProcess(DWORD pid, std::wstring& name, std::wstring& path);
void WatchUsage();
void ShowTooltip(HWND band, bool show);
void UpdateTooltip();
std::wstring FormatBytes(double bytes, int unit);
std::wstring DatabaseStatus();
void OpenUrl(const wchar_t* url);
void PrepareLinks(HWND dialog, const int* ids, int count);
INT_PTR LinkMessage(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam);
COLORREF DefaultTextColor();

class ThemeScope {
public:
    ThemeScope();
    ~ThemeScope();

private:
    ULONG_PTR cookie = 0;
};

bool DarkModeActive();
FARPROC ComctlProc(const char* name);
bool DarkGroupDraw(HWND dialog, LPARAM lparam);

struct ListSort {
    int column = -1;
    bool descending = false;
    bool keyed = false;
};

void SortList(HWND list, ListSort& sort, int clicked);
void InitControls();
void ApplyDark(HWND dialog);
void ApplyDarkSheet(HWND sheet);
void FitSheet(HWND sheet, int width, int height);
void SetButtonIcon(HWND dialog, int id, UINT icon);
INT_PTR DarkMessage(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam);
COLORREF LinkColor();
COLORREF AccentText(bool dark);

extern const wchar_t kWebsiteCom[];
extern const wchar_t kDocsCom[];
extern const wchar_t kNotesCom[];
