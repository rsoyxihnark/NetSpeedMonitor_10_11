#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "nsm.h"
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <cstdio>
#include <map>

namespace {

const UINT kRefresh = 1;
const int kKill = 40006;
const int kCopyName = 40010;
const int kCopyPath = 40008;

HWND g_connections = nullptr;
bool g_winsock = false;

struct Entry {
    std::wstring process;
    std::wstring path;
    DWORD pid;
    std::wstring local;
    std::wstring remote;
    std::wstring state;
};

std::vector<Entry> g_entries;
ListSort g_connectionsSort;
HIMAGELIST g_images = nullptr;
std::map<std::wstring, int> g_icons;

HIMAGELIST CreateImages() {
    typedef HIMAGELIST(WINAPI * Create)(int, int, UINT, int, int);
    typedef int(WINAPI * Replace)(HIMAGELIST, int, HICON);
    Create create = (Create)(void*)ComctlProc("ImageList_Create");
    Replace replace = (Replace)(void*)ComctlProc("ImageList_ReplaceIcon");
    if (!create || !replace) return nullptr;
    HIMAGELIST images = create(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), ILC_COLOR32 | ILC_MASK, 16, 16);
    if (images) replace(images, -1, LoadUiIcon(108, 16));
    return images;
}

int IconIndex(const std::wstring& path) {
    if (!g_images || path.empty()) return 0;
    auto found = g_icons.find(path);
    if (found != g_icons.end()) return found->second;
    int index = 0;
    SHFILEINFOW info = {};
    if (SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_SMALLICON | SHGFI_SHELLICONSIZE) && info.hIcon) {
        typedef int(WINAPI * Replace)(HIMAGELIST, int, HICON);
        Replace replace = (Replace)(void*)ComctlProc("ImageList_ReplaceIcon");
        int added = replace ? replace(g_images, -1, info.hIcon) : -1;
        if (added >= 0) index = added;
        DestroyIcon(info.hIcon);
    }
    g_icons[path] = index;
    return index;
}

int EntryAt(HWND list, int item) {
    if (item < 0) return -1;
    LVITEMW row = {};
    row.mask = LVIF_PARAM;
    row.iItem = item;
    if (!ListView_GetItem(list, &row) || row.lParam < 0 || row.lParam >= (LPARAM)g_entries.size()) return -1;
    return (int)row.lParam;
}

const wchar_t* TcpState(DWORD state) {
    switch (state) {
    case MIB_TCP_STATE_CLOSED: return L"CLOSED";
    case MIB_TCP_STATE_LISTEN: return L"LISTENING";
    case MIB_TCP_STATE_SYN_SENT: return L"SYN_SENT";
    case MIB_TCP_STATE_SYN_RCVD: return L"SYN_RECEIVED";
    case MIB_TCP_STATE_ESTAB: return L"ESTABLISHED";
    case MIB_TCP_STATE_FIN_WAIT1: return L"FIN_WAIT_1";
    case MIB_TCP_STATE_FIN_WAIT2: return L"FIN_WAIT_2";
    case MIB_TCP_STATE_CLOSE_WAIT: return L"CLOSE_WAIT";
    case MIB_TCP_STATE_CLOSING: return L"CLOSING";
    case MIB_TCP_STATE_LAST_ACK: return L"LAST_ACK";
    case MIB_TCP_STATE_TIME_WAIT: return L"TIME_WAIT";
    case MIB_TCP_STATE_DELETE_TCB: return L"DELETE_TCB";
    default: return L"";
    }
}

std::wstring HostName() {
    char name[256] = "";
    if (gethostname(name, sizeof(name)) != 0) return L"";
    wchar_t wide[256];
    MultiByteToWideChar(CP_ACP, 0, name, -1, wide, 256);
    return wide;
}

std::wstring Endpoint(DWORD address, DWORD port, bool resolve, const char* protocol) {
    in_addr in;
    in.S_un.S_addr = address;
    wchar_t text[128];
    std::wstring host;
    if (resolve && (address == 0 || address == htonl(INADDR_LOOPBACK))) host = HostName();
    if (host.empty()) {
        char buffer[INET_ADDRSTRLEN] = "";
        inet_ntop(AF_INET, &in, buffer, sizeof(buffer));
        wchar_t wide[INET_ADDRSTRLEN];
        MultiByteToWideChar(CP_ACP, 0, buffer, -1, wide, INET_ADDRSTRLEN);
        host = wide;
    }
    u_short number = ntohs((u_short)port);
    servent* service = resolve ? getservbyport(htons(number), protocol) : nullptr;
    if (service && service->s_name) swprintf(text, 128, L"%ls:%hs", host.c_str(), service->s_name);
    else swprintf(text, 128, L"%ls:%u", host.c_str(), number);
    return text;
}

void Describe(DWORD pid, std::map<DWORD, std::pair<std::wstring, std::wstring>>& cache, Entry& entry) {
    entry.pid = pid;
    auto found = cache.find(pid);
    if (found == cache.end()) {
        std::wstring path;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (process) {
            wchar_t buffer[MAX_PATH];
            DWORD size = MAX_PATH;
            if (QueryFullProcessImageNameW(process, 0, buffer, &size)) path = buffer;
            CloseHandle(process);
        }
        std::wstring name = path.empty() ? (pid == 0 ? L"System Idle Process" : pid == 4 ? L"System" : L"") : path.substr(path.find_last_of(L'\\') + 1);
        found = cache.emplace(pid, std::make_pair(name, path)).first;
    }
    entry.process = found->second.first;
    entry.path = found->second.second;
}

template <typename Table>
std::vector<BYTE> ReadTable(Table read, ULONG kind) {
    std::vector<BYTE> buffer;
    DWORD size = 0;
    if (read(nullptr, &size, FALSE, AF_INET, kind, 0) != ERROR_INSUFFICIENT_BUFFER) return buffer;
    buffer.resize(size + 4096);
    size = (DWORD)buffer.size();
    if (read(buffer.data(), &size, FALSE, AF_INET, kind, 0) != NO_ERROR) buffer.clear();
    return buffer;
}

DWORD WINAPI ReadTcp(PVOID table, PDWORD size, BOOL order, ULONG family, ULONG kind, ULONG reserved) {
    return GetExtendedTcpTable(table, size, order, family, (TCP_TABLE_CLASS)kind, reserved);
}

DWORD WINAPI ReadUdp(PVOID table, PDWORD size, BOOL order, ULONG family, ULONG kind, ULONG reserved) {
    return GetExtendedUdpTable(table, size, order, family, (UDP_TABLE_CLASS)kind, reserved);
}

void Collect(HWND dialog) {
    Settings& settings = AppSettings();
    bool resolve = IsDlgButtonChecked(dialog, 4904) == BST_CHECKED;
    bool unconnected = IsDlgButtonChecked(dialog, 4903) == BST_CHECKED;
    std::map<DWORD, std::pair<std::wstring, std::wstring>> cache;
    g_entries.clear();
    if (IsDlgButtonChecked(dialog, 4901) == BST_CHECKED) {
        std::vector<BYTE> buffer = ReadTable(ReadTcp, TCP_TABLE_OWNER_PID_ALL);
        if (!buffer.empty()) {
            MIB_TCPTABLE_OWNER_PID* table = (MIB_TCPTABLE_OWNER_PID*)buffer.data();
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const MIB_TCPROW_OWNER_PID& row = table->table[i];
                bool open = row.dwState == MIB_TCP_STATE_LISTEN || row.dwRemoteAddr == 0;
                if (open && !unconnected) continue;
                Entry entry;
                Describe(row.dwOwningPid, cache, entry);
                entry.local = Endpoint(row.dwLocalAddr, row.dwLocalPort, resolve, "tcp");
                entry.remote = open ? L"" : Endpoint(row.dwRemoteAddr, row.dwRemotePort, resolve, "tcp");
                entry.state = std::wstring(L"TCP ") + TcpState(row.dwState);
                g_entries.push_back(entry);
            }
        }
    }
    if (IsDlgButtonChecked(dialog, 4902) == BST_CHECKED && unconnected) {
        std::vector<BYTE> buffer = ReadTable(ReadUdp, UDP_TABLE_OWNER_PID);
        if (!buffer.empty()) {
            MIB_UDPTABLE_OWNER_PID* table = (MIB_UDPTABLE_OWNER_PID*)buffer.data();
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const MIB_UDPROW_OWNER_PID& row = table->table[i];
                Entry entry;
                Describe(row.dwOwningPid, cache, entry);
                entry.local = Endpoint(row.dwLocalAddr, row.dwLocalPort, resolve, "udp");
                entry.state = L"UDP";
                g_entries.push_back(entry);
            }
        }
    }
    settings.SetInt(ConnectionsTcp, IsDlgButtonChecked(dialog, 4901) == BST_CHECKED);
    settings.SetInt(ConnectionsUdp, IsDlgButtonChecked(dialog, 4902) == BST_CHECKED);
    settings.SetInt(ConnectionsUnconnected, unconnected);
    settings.SetInt(ConnectionsHostnames, resolve);
}

void Fill(HWND dialog) {
    HWND list = GetDlgItem(dialog, 4906);
    int selected = EntryAt(list, ListView_GetNextItem(list, -1, LVNI_SELECTED));
    std::wstring key;
    if (selected >= 0) key = std::to_wstring(g_entries[selected].pid) + g_entries[selected].local + g_entries[selected].remote;
    int top = ListView_GetTopIndex(list);
    Collect(dialog);
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    for (size_t i = 0; i < g_entries.size(); ++i) {
        const Entry& entry = g_entries[i];
        std::wstring pid = std::to_wstring(entry.pid);
        LVITEMW item = {};
        item.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE;
        item.iItem = (int)i;
        item.lParam = (LPARAM)i;
        item.iImage = IconIndex(entry.path);
        item.pszText = (LPWSTR)entry.process.c_str();
        ListView_InsertItem(list, &item);
        ListView_SetItemText(list, (int)i, 1, (LPWSTR)pid.c_str());
        ListView_SetItemText(list, (int)i, 2, (LPWSTR)entry.local.c_str());
        ListView_SetItemText(list, (int)i, 3, (LPWSTR)entry.remote.c_str());
        ListView_SetItemText(list, (int)i, 4, (LPWSTR)entry.state.c_str());
        if (!key.empty() && key == pid + entry.local + entry.remote) ListView_SetItemState(list, (int)i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
    SortList(list, g_connectionsSort, -1);
    if (top > 0 && top < (int)g_entries.size()) {
        RECT row;
        if (ListView_GetItemRect(list, 0, &row, LVIR_BOUNDS)) ListView_Scroll(list, 0, top * (row.bottom - row.top));
    }
    ListView_SetColumnWidth(list, 4, LVSCW_AUTOSIZE_USEHEADER);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
}

void SetRefresh(HWND dialog, bool on) {
    AppSettings().SetInt(ConnectionsRefresh, on ? 1 : 0);
    SendDlgItemMessageW(dialog, 4905, BM_SETIMAGE, IMAGE_ICON, (LPARAM)LoadUiIcon(on ? 104 : 105, 16));
    if (on) SetTimer(dialog, kRefresh, 1000, nullptr);
    else KillTimer(dialog, kRefresh);
}

void Copy(HWND dialog, const std::wstring& text) {
    if (!OpenClipboard(dialog)) return;
    EmptyClipboard();
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
    if (memory) {
        memcpy(GlobalLock(memory), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(memory);
        if (!SetClipboardData(CF_UNICODETEXT, memory)) GlobalFree(memory);
    }
    CloseClipboard();
}

void ContextMenu(HWND dialog, POINT point) {
    HWND list = GetDlgItem(dialog, 4906);
    int item = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    int selected = EntryAt(list, item);
    if (selected < 0) return;
    Entry entry = g_entries[selected];
    HMENU menu = LoadUiMenu(128);
    if (!menu) return;
    HMENU popup = GetSubMenu(menu, 0);
    if (entry.path.empty()) EnableMenuItem(popup, kCopyPath, MF_BYCOMMAND | MF_GRAYED);
    if (entry.pid <= 4) EnableMenuItem(popup, kKill, MF_BYCOMMAND | MF_GRAYED);
    if (point.x == -1 && point.y == -1) {
        RECT rect;
        ListView_GetItemRect(list, item, &rect, LVIR_LABEL);
        point = {rect.left, rect.bottom};
        ClientToScreen(list, &point);
    }
    int command = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, dialog, nullptr);
    DestroyMenu(menu);
    if (command == kCopyName) Copy(dialog, entry.process);
    else if (command == kCopyPath) Copy(dialog, entry.path);
    else if (command == kKill) {
        HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, entry.pid);
        if (process) {
            TerminateProcess(process, 1);
            CloseHandle(process);
        }
        Fill(dialog);
    }
}

INT_PTR CALLBACK ConnectionsProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    INT_PTR dark = DarkMessage(dialog, message, wparam, lparam);
    if (dark) return dark;
    Settings& settings = AppSettings();
    switch (message) {
    case WM_INITDIALOG: {
        g_connections = dialog;
        g_connectionsSort = ListSort();
        g_icons.clear();
        SendMessageW(dialog, WM_SETICON, ICON_SMALL, (LPARAM)LoadUiIcon(101, 16));
        SendMessageW(dialog, WM_SETICON, ICON_BIG, (LPARAM)LoadUiIcon(101, 32));
        SetWindowTextW(dialog, L"NetSpeedMonitor");
        CenterWindow(dialog);
        HWND list = GetDlgItem(dialog, 4906);
        ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        g_images = CreateImages();
        if (g_images) ListView_SetImageList(list, g_images, LVSIL_SMALL);
        RECT rect;
        GetClientRect(list, &rect);
        int width = rect.right - GetSystemMetrics(SM_CXVSCROLL);
        static const int share[5] = {22, 9, 25, 25, 19};
        for (int c = 0; c < 5; ++c) {
            std::wstring title = Str(6800 + c);
            LVCOLUMNW column = {};
            column.mask = LVCF_TEXT | LVCF_WIDTH;
            column.cx = width * share[c] / 100;
            column.pszText = (LPWSTR)title.c_str();
            ListView_InsertColumn(list, c, &column);
        }
        CheckDlgButton(dialog, 4901, settings.Int(ConnectionsTcp) ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, 4902, settings.Int(ConnectionsUdp) ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, 4903, settings.Int(ConnectionsUnconnected) ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, 4904, settings.Int(ConnectionsHostnames) ? BST_CHECKED : BST_UNCHECKED);
        SetRefresh(dialog, settings.Int(ConnectionsRefresh) == 1);
        Fill(dialog);
        return TRUE;
    }
    case WM_TIMER:
        if (wparam == kRefresh) Fill(dialog);
        return TRUE;
    case WM_CONTEXTMENU:
        if ((HWND)wparam == GetDlgItem(dialog, 4906)) {
            ContextMenu(dialog, {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            return TRUE;
        }
        break;
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case 4901:
        case 4902:
        case 4903:
        case 4904:
            Fill(dialog);
            break;
        case 4905:
            SetRefresh(dialog, settings.Int(ConnectionsRefresh) != 1);
            break;
        case 4907:
        case IDCANCEL:
            EndDialog(dialog, 0);
            break;
        }
        return TRUE;
    case WM_NOTIFY: {
        NMHDR* header = (NMHDR*)lparam;
        if (header->idFrom == 4906 && header->code == LVN_COLUMNCLICK) {
            SortList(header->hwndFrom, g_connectionsSort, ((NMLISTVIEW*)lparam)->iSubItem);
            return TRUE;
        }
        break;
    }
    case WM_DESTROY:
        KillTimer(dialog, kRefresh);
        settings.Save();
        g_connections = nullptr;
        g_images = nullptr;
        g_icons.clear();
        break;
    }
    return FALSE;
}

}

void ShowConnections(HWND) {
    if (g_connections) {
        SetForegroundWindow(g_connections);
        return;
    }
    if (!g_winsock) {
        WSADATA data;
        g_winsock = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }
    const DLGTEMPLATE* tmpl = DialogTemplate(2009);
    ThemeScope scope;
    if (tmpl) DialogBoxIndirectParamW(g_module, tmpl, nullptr, ConnectionsProc, 0);
}
