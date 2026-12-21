#include "nsm.h"
#include "usage.h"
#include <cstring>
#include <deque>
#include <map>

namespace {

const DWORD kWindow = 900;
const DWORD kRecent = 5000;

struct Sample {
    DWORD tick;
    UsageRow rows[kUsageRows];
};

HANDLE g_wanted = nullptr;
const UsageRow* g_rows = nullptr;
std::deque<Sample> g_samples;
std::map<DWORD, std::pair<std::wstring, std::wstring>> g_names;
DWORD g_namesTick = 0;

ULONGLONG Moved(const UsageRow& before, const UsageRow& now) {
    return before.key == now.key && before.bytes <= now.bytes ? now.bytes - before.bytes : now.bytes;
}

bool SampleUsage() {
    if (!g_wanted) g_wanted = OpenEventW(EVENT_MODIFY_STATE, FALSE, kUsageWanted);
    if (!g_wanted) return false;
    SetEvent(g_wanted);
    if (!g_rows) {
        HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, kUsageMap);
        if (!mapping) return false;
        g_rows = (const UsageRow*)MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
        if (!g_rows) {
            CloseHandle(mapping);
            return false;
        }
    }
    g_samples.emplace_back();
    Sample& sample = g_samples.back();
    sample.tick = GetTickCount();
    memcpy(sample.rows, g_rows, sizeof(sample.rows));
    while (g_samples.size() > 1 && sample.tick - g_samples[1].tick >= kRecent) g_samples.pop_front();
    return true;
}

}

bool ReadUsage(std::vector<ProcessUsage>& out) {
    out.clear();
    if (!SampleUsage()) return false;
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
    if (GetTickCount() - g_namesTick > 30000) {
        g_names.clear();
        g_namesTick = GetTickCount();
    }
    auto found = g_names.find(pid);
    if (found == g_names.end()) {
        std::wstring image;
        HANDLE process = pid > 4 ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
        if (process) {
            wchar_t buffer[MAX_PATH];
            DWORD size = MAX_PATH;
            if (QueryFullProcessImageNameW(process, 0, buffer, &size)) image = buffer;
            CloseHandle(process);
        }
        std::wstring label = image.empty() ? (pid == 4 ? L"System" : Str(6801) + L" " + std::to_wstring(pid)) : image.substr(image.find_last_of(L'\\') + 1);
        found = g_names.emplace(pid, std::make_pair(label, image)).first;
    }
    name = found->second.first;
    path = found->second.second;
}

void WatchUsage() {
    std::vector<ProcessUsage> usage;
    std::wstring name;
    std::wstring path;
    ReadUsage(usage);
    for (const ProcessUsage& row : usage) DescribeProcess(row.pid, name, path);
}
