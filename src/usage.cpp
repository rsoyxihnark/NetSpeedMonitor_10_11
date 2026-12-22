#include "nsm.h"
#include "usage.h"
#include <winternl.h>
#include <cstring>
#include <deque>
#include <map>

namespace {

const DWORD kWindow = 900;
const DWORD kRecent = 5000;
const DWORD kFresh = 750;

struct Sample {
    DWORD tick;
    UsageRow rows[kUsageRows];
};

HANDLE g_wanted = nullptr;
const UsageMap* g_map = nullptr;
std::deque<Sample> g_samples;
std::map<DWORD, std::pair<std::wstring, std::wstring>> g_names;
std::map<DWORD, std::pair<std::wstring, int>> g_services;
DWORD g_servicesTick = 0;

ULONGLONG Moved(const UsageRow& before, const UsageRow& now) {
    return before.key == now.key && before.bytes <= now.bytes ? now.bytes - before.bytes : now.bytes;
}

bool SampleUsage() {
    if (!g_wanted) g_wanted = OpenEventW(EVENT_MODIFY_STATE, FALSE, kUsageWanted);
    if (!g_wanted) return false;
    SetEvent(g_wanted);
    if (!g_map) {
        HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, kUsageMap);
        if (!mapping) return false;
        g_map = (const UsageMap*)MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
        if (!g_map) {
            CloseHandle(mapping);
            return false;
        }
    }
    g_samples.emplace_back();
    Sample& sample = g_samples.back();
    sample.tick = GetTickCount();
    memcpy(sample.rows, g_map->rows, sizeof(sample.rows));
    while (g_samples.size() > 1 && sample.tick - g_samples[1].tick >= kRecent) g_samples.pop_front();
    return true;
}

std::wstring DrivePath(const std::wstring& path) {
    wchar_t device[MAX_PATH];
    for (wchar_t drive[] = L"A:"; drive[0] <= L'Z'; ++drive[0]) {
        if (!QueryDosDeviceW(drive, device, MAX_PATH)) continue;
        size_t length = wcslen(device);
        if (path.size() > length && path[length] == L'\\' && !_wcsnicmp(path.c_str(), device, length)) return drive + path.substr(length);
    }
    return path;
}

std::wstring RunningPath(DWORD pid) {
    wchar_t buffer[MAX_PATH];
    DWORD size = MAX_PATH;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    bool opened = process && QueryFullProcessImageNameW(process, 0, buffer, &size);
    if (process) CloseHandle(process);
    if (opened) return std::wstring(buffer, size);
    struct {
        HANDLE pid;
        UNICODE_STRING name;
    } query = {(HANDLE)(ULONG_PTR)pid, {0, sizeof(buffer), buffer}};
    if (NtQuerySystemInformation((SYSTEM_INFORMATION_CLASS)88, &query, sizeof(query), nullptr) < 0) return L"";
    return DrivePath(std::wstring(buffer, query.name.Length / sizeof(wchar_t)));
}

std::wstring StartedPath(DWORD pid) {
    if (!g_map) return L"";
    const UsageStart& start = g_map->starts[(pid >> 2) & (kUsageStarts - 1)];
    if (start.pid != (LONG)pid) return L"";
    std::wstring path(start.path, wcsnlen(start.path, MAX_PATH));
    MemoryBarrier();
    return start.pid == (LONG)pid ? DrivePath(path) : L"";
}

std::wstring ServiceIn(DWORD pid) {
    if (!g_servicesTick || GetTickCount() - g_servicesTick > 10000) {
        g_servicesTick = GetTickCount();
        g_services.clear();
        std::vector<ULONGLONG> buffer(16 * 1024);
        DWORD more = 0;
        DWORD count = 0;
        DWORD next = 0;
        SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE);
        if (manager) {
            EnumServicesStatusExW(manager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_ACTIVE, (BYTE*)buffer.data(), (DWORD)(buffer.size() * sizeof(ULONGLONG)), &more, &count, &next, nullptr);
            CloseServiceHandle(manager);
        }
        const ENUM_SERVICE_STATUS_PROCESSW* services = (const ENUM_SERVICE_STATUS_PROCESSW*)buffer.data();
        for (DWORD i = 0; i < count; ++i) {
            std::pair<std::wstring, int>& service = g_services[services[i].ServiceStatusProcess.dwProcessId];
            if (!service.second++) service.first = services[i].lpDisplayName;
        }
    }
    auto found = g_services.find(pid);
    if (found == g_services.end()) return L"";
    return L": " + found->second.first + (found->second.second > 1 ? L" +" + std::to_wstring(found->second.second - 1) : L"");
}

}

bool ReadUsage(std::vector<ProcessUsage>& out) {
    out.clear();
    bool fresh = !g_samples.empty() && GetTickCount() - g_samples.back().tick < kFresh;
    if (!fresh && !SampleUsage()) return false;
    const Sample& now = g_samples.back();
    const Sample& oldest = g_samples.front();
    const Sample* base = &oldest;
    for (const Sample& sample : g_samples) {
        if (now.tick - sample.tick >= kWindow) base = &sample;
    }
    DWORD span = now.tick - base->tick;
    if (!span) return true;
    for (DWORD i = 0; i < kUsageRows; ++i) {
        if (!now.rows[i].key || !Moved(oldest.rows[i], now.rows[i])) continue;
        out.push_back({now.rows[i].key - 1, Moved(base->rows[i], now.rows[i]) * 1000.0 / span});
    }
    return true;
}

void DescribeProcess(DWORD pid, std::wstring& name, std::wstring& path) {
    path = pid > 4 ? RunningPath(pid) : L"";
    bool running = !path.empty();
    if (!running && pid > 4) path = StartedPath(pid);
    auto known = g_names.find(pid);
    if (known != g_names.end() && (running ? path == known->second.second : path.empty() || path == known->second.second)) {
        name = known->second.first;
        path = known->second.second;
        return;
    }
    name = path.empty() ? (pid == 4 ? L"System" : Str(6801) + L" " + std::to_wstring(pid)) : path.substr(path.find_last_of(L'\\') + 1);
    if (path.empty()) return;
    if (running && !lstrcmpiW(name.c_str(), L"svchost.exe")) name += ServiceIn(pid);
    if (g_names.size() > kUsageRows) g_names.clear();
    g_names[pid] = std::make_pair(name, path);
}

void WatchUsage() {
    std::vector<ProcessUsage> usage;
    std::wstring name;
    std::wstring path;
    SampleUsage();
    ReadUsage(usage);
    for (const ProcessUsage& row : usage) {
        if (!g_names.count(row.pid)) DescribeProcess(row.pid, name, path);
    }
}
