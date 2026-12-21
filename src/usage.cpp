#include "nsm.h"
#include "usage.h"
#include <map>

namespace {

HANDLE g_wanted = nullptr;
const UsageMap* g_map = nullptr;
std::map<DWORD, std::pair<std::wstring, std::wstring>> g_names;
DWORD g_namesTick = 0;

}

bool ReadUsage(std::vector<ProcessUsage>& out) {
    out.clear();
    if (!g_wanted) g_wanted = OpenEventW(EVENT_MODIFY_STATE, FALSE, kUsageWanted);
    if (!g_wanted) return false;
    SetEvent(g_wanted);
    if (!g_map) {
        HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, kUsageMap);
        if (!mapping) return false;
        g_map = (const UsageMap*)MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(UsageMap));
        CloseHandle(mapping);
        if (!g_map) return false;
    }
    UsageRow rows[kUsageRows];
    for (int attempt = 0; attempt < 8; ++attempt) {
        LONG before = g_map->sequence;
        MemoryBarrier();
        DWORD tick = g_map->tick;
        DWORD span = g_map->span;
        DWORD count = g_map->count < kUsageRows ? g_map->count : kUsageRows;
        memcpy(rows, (const void*)g_map->rows, count * sizeof(UsageRow));
        MemoryBarrier();
        if ((before & 1) || g_map->sequence != before) continue;
        if (!span || GetTickCount() - tick > 2500) return false;
        for (DWORD i = 0; i < count; ++i) out.push_back({rows[i].pid, rows[i].sent * 1000.0 / span, rows[i].recv * 1000.0 / span});
        return true;
    }
    return false;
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
