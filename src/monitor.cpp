#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include "nsm.h"

const Unit kUnits[10] = {
    {L"kbit/s", 8.0 / 1000},
    {L"Kibit/s", 8.0 / 1024},
    {L"kB/s", 1.0 / 1000},
    {L"KiB/s", 1.0 / 1024},
    {L"Mbit/s", 8.0 / 1000000},
    {L"Mibit/s", 8.0 / 1048576},
    {L"MB/s", 1.0 / 1000000},
    {L"MiB/s", 1.0 / 1048576},
    {L"MB/min", 60.0 / 1000000},
    {L"MiB/min", 60.0 / 1048576},
};

namespace {

bool ReadRow(DWORD index, MIB_IF_ROW2& row) {
    ZeroMemory(&row, sizeof(row));
    row.InterfaceIndex = index;
    return GetIfEntry2(&row) == NO_ERROR;
}

}

std::vector<Adapter> ListAdapters() {
    std::vector<Adapter> adapters;
    ULONG size = 0;
    if (GetInterfaceInfo(nullptr, &size) != ERROR_INSUFFICIENT_BUFFER || !size) return adapters;
    std::vector<BYTE> buffer(size);
    IP_INTERFACE_INFO* info = (IP_INTERFACE_INFO*)buffer.data();
    if (GetInterfaceInfo(info, &size) != NO_ERROR) return adapters;
    for (LONG i = 0; i < info->NumAdapters; ++i) {
        MIB_IF_ROW2 row;
        if (ReadRow(info->Adapter[i].Index, row)) adapters.push_back({row.InterfaceIndex, row.Description});
    }
    return adapters;
}

bool Monitor::Find(DWORD& found) {
    Settings& settings = AppSettings();
    std::vector<Adapter> adapters = ListAdapters();
    if (adapters.empty()) return false;
    for (const Adapter& adapter : adapters) {
        if (adapter.name == settings.Text(CoreInterface)) {
            found = adapter.index;
            return true;
        }
    }
    if (!settings.Text(CoreInterface).empty()) return false;
    ULONG64 best = 0;
    const Adapter* pick = &adapters[0];
    for (const Adapter& adapter : adapters) {
        MIB_IF_ROW2 row;
        if (ReadRow(adapter.index, row) && row.OperStatus == IfOperStatusUp && row.InOctets + row.OutOctets >= best) {
            best = row.InOctets + row.OutOctets;
            pick = &adapter;
        }
    }
    settings.SetText(CoreInterface, pick->name);
    settings.Save();
    found = pick->index;
    return true;
}

bool Monitor::Sample() {
    const std::wstring& wanted = AppSettings().Text(CoreInterface);
    MIB_IF_ROW2 row;
    bool fresh = false;
    if (!ready || wanted != name || !ReadRow(index, row) || wanted != row.Description) {
        DWORD found = 0;
        if (!Find(found) || !ReadRow(found, row)) {
            ready = false;
            sentRate = recvRate = 0;
            deltaSent = deltaRecv = 0;
            return false;
        }
        fresh = !ready || found != index;
        index = found;
        name = AppSettings().Text(CoreInterface);
    }
    ULONGLONG tick = GetTickCount64();
    if (fresh) {
        lastSent = row.OutOctets;
        lastRecv = row.InOctets;
        lastTick = tick;
        sentRate = recvRate = 0;
        deltaSent = deltaRecv = 0;
        sessionSent = sessionRecv = 0;
        ready = true;
        return true;
    }
    double seconds = (tick - lastTick) / 1000.0;
    ULONG64 sent = row.OutOctets >= lastSent ? row.OutOctets - lastSent : 0;
    ULONG64 recv = row.InOctets >= lastRecv ? row.InOctets - lastRecv : 0;
    lastSent = row.OutOctets;
    lastRecv = row.InOctets;
    lastTick = tick;
    deltaSent = (double)sent;
    deltaRecv = (double)recv;
    sessionSent += deltaSent;
    sessionRecv += deltaRecv;
    if (seconds > 0.05) {
        sentRate = sent / seconds;
        recvRate = recv / seconds;
    }
    return true;
}

Monitor& AppMonitor() {
    static Monitor monitor;
    return monitor;
}

void Monitor::ResetSession() {
    sessionSent = sessionRecv = 0;
}
