#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>
#include <sddl.h>
#include <cstddef>
#include <cstring>
#include "../usage.h"

namespace {

const wchar_t kService[] = L"NetSpeedMonitor";
const wchar_t kSession[] = L"NetSpeedMonitorUsage";
const GUID kNetwork = {0x7dd42a49, 0x5329, 0x4832, {0x8d, 0xfd, 0x43, 0xd9, 0x79, 0x15, 0x3a, 0x88}};
const DWORD kSlots = 1024;
const DWORD kIdleSeconds = 5;
const ULONG kFilterEventId = 0x80000200;

struct Slot {
    DWORD key;
    DWORD sent;
    DWORD recv;
};

struct Properties {
    EVENT_TRACE_PROPERTIES base;
    wchar_t name[64];
};

struct IdFilter {
    BOOLEAN filterIn;
    UCHAR reserved;
    USHORT count;
    USHORT events[8];
};

SERVICE_STATUS_HANDLE g_handle = nullptr;
SERVICE_STATUS g_status = {SERVICE_WIN32_OWN_PROCESS, SERVICE_START_PENDING, 0, NO_ERROR, 0, 0, 0};
HANDLE g_stop = nullptr;
HANDLE g_wanted = nullptr;
UsageMap* g_map = nullptr;
SRWLOCK g_lock = SRWLOCK_INIT;
Slot g_tables[2][kSlots];
Slot* g_live = g_tables[0];

void Report(DWORD state) {
    g_status.dwCurrentState = state;
    g_status.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    g_status.dwWaitHint = state == SERVICE_RUNNING || state == SERVICE_STOPPED ? 0 : 5000;
    SetServiceStatus(g_handle, &g_status);
}

void Count(DWORD pid, DWORD size, bool sent) {
    DWORD key = pid + 1;
    AcquireSRWLockExclusive(&g_lock);
    for (DWORD probe = 0, at = (pid >> 2) & (kSlots - 1); probe < kSlots; ++probe, at = (at + 1) & (kSlots - 1)) {
        Slot& slot = g_live[at];
        if (slot.key != key && slot.key) continue;
        slot.key = key;
        if (sent) slot.sent += size;
        else slot.recv += size;
        break;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

bool Loopback(const BYTE* address, bool v6) {
    if (!v6) return address[0] == 127;
    static const BYTE kLoopback[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    return memcmp(address, kLoopback, 16) == 0;
}

void WINAPI OnEvent(PEVENT_RECORD record) {
    bool sent;
    bool v6;
    switch (record->EventHeader.EventDescriptor.Id) {
    case 10: case 42: sent = true; v6 = false; break;
    case 11: case 43: sent = false; v6 = false; break;
    case 26: case 58: sent = true; v6 = true; break;
    case 27: case 59: sent = false; v6 = true; break;
    default: return;
    }
    DWORD length = v6 ? 40 : 16;
    if (record->UserDataLength < length) return;
    const BYTE* data = (const BYTE*)record->UserData;
    if (Loopback(data + 8, v6) || Loopback(data + 8 + (length - 8) / 2, v6)) return;
    DWORD pid;
    DWORD size;
    memcpy(&pid, data, 4);
    memcpy(&size, data + 4, 4);
    Count(pid, size, sent);
}

DWORD WINAPI Consume(LPVOID handle) {
    ProcessTrace((PTRACEHANDLE)handle, 1, nullptr, nullptr);
    return 0;
}

void Prepare(Properties& props) {
    ZeroMemory(&props, sizeof(props));
    props.base.Wnode.BufferSize = sizeof(props);
    props.base.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    props.base.Wnode.ClientContext = 1;
    props.base.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
    props.base.BufferSize = 64;
    props.base.MinimumBuffers = 4;
    props.base.MaximumBuffers = 16;
    props.base.FlushTimer = 1;
    props.base.LoggerNameOffset = offsetof(Properties, name);
}

void Halt() {
    Properties props;
    Prepare(props);
    ControlTraceW(0, kSession, &props.base, EVENT_TRACE_CONTROL_STOP);
}

bool Start(TRACEHANDLE& consumer, HANDLE& thread) {
    Properties props;
    Prepare(props);
    TRACEHANDLE session = 0;
    ULONG result = StartTraceW(&session, kSession, &props.base);
    if (result == ERROR_ALREADY_EXISTS) {
        Halt();
        Prepare(props);
        result = StartTraceW(&session, kSession, &props.base);
    }
    if (result != ERROR_SUCCESS) return false;
    IdFilter ids = {TRUE, 0, 8, {10, 11, 26, 27, 42, 43, 58, 59}};
    EVENT_FILTER_DESCRIPTOR filter = {(ULONGLONG)(ULONG_PTR)&ids, sizeof(ids), kFilterEventId};
    ENABLE_TRACE_PARAMETERS params = {};
    params.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
    params.EnableFilterDesc = &filter;
    params.FilterDescCount = 1;
    result = EnableTraceEx2(session, &kNetwork, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION, 0x30, 0, 0, &params);
    if (result != ERROR_SUCCESS) result = EnableTraceEx2(session, &kNetwork, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION, 0x30, 0, 0, nullptr);
    EVENT_TRACE_LOGFILEW log = {};
    log.LoggerName = (LPWSTR)kSession;
    log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    log.EventRecordCallback = OnEvent;
    consumer = result == ERROR_SUCCESS ? OpenTraceW(&log) : INVALID_PROCESSTRACE_HANDLE;
    thread = consumer != INVALID_PROCESSTRACE_HANDLE ? CreateThread(nullptr, 0, Consume, &consumer, 0, nullptr) : nullptr;
    if (thread) return true;
    if (consumer != INVALID_PROCESSTRACE_HANDLE) CloseTrace(consumer);
    Halt();
    return false;
}

void Stop(TRACEHANDLE consumer, HANDLE thread) {
    Halt();
    WaitForSingleObject(thread, 5000);
    CloseTrace(consumer);
    CloseHandle(thread);
}

void Publish(DWORD span) {
    AcquireSRWLockExclusive(&g_lock);
    Slot* full = g_live;
    g_live = full == g_tables[0] ? g_tables[1] : g_tables[0];
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedIncrement(&g_map->sequence);
    DWORD count = 0;
    for (DWORD i = 0; i < kSlots && count < kUsageRows; ++i) {
        if (!full[i].key) continue;
        g_map->rows[count++] = {full[i].key - 1, full[i].sent, full[i].recv};
    }
    g_map->count = count;
    g_map->span = span;
    g_map->tick = GetTickCount();
    InterlockedIncrement(&g_map->sequence);
    ZeroMemory(full, sizeof(g_tables[0]));
}

void Run() {
    HANDLE both[2] = {g_stop, g_wanted};
    while (WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
        TRACEHANDLE consumer = 0;
        HANDLE thread = nullptr;
        if (!Start(consumer, thread)) {
            if (WaitForSingleObject(g_stop, 10000) == WAIT_OBJECT_0) return;
            continue;
        }
        DWORD last = GetTickCount();
        DWORD idle = 0;
        while (idle < kIdleSeconds && WaitForSingleObject(g_stop, 1000) == WAIT_TIMEOUT) {
            DWORD now = GetTickCount();
            Publish(now - last);
            last = now;
            idle = WaitForSingleObject(g_wanted, 0) == WAIT_OBJECT_0 ? 0 : idle + 1;
        }
        Stop(consumer, thread);
        AcquireSRWLockExclusive(&g_lock);
        ZeroMemory(g_tables, sizeof(g_tables));
        ReleaseSRWLockExclusive(&g_lock);
    }
}

HANDLE Shared(const wchar_t* sddl, bool mapping) {
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor, nullptr)) return nullptr;
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), descriptor, FALSE};
    HANDLE handle = mapping ? CreateFileMappingW(INVALID_HANDLE_VALUE, &attributes, PAGE_READWRITE, 0, sizeof(UsageMap), kUsageMap) : CreateEventW(&attributes, FALSE, FALSE, kUsageWanted);
    LocalFree(descriptor);
    return handle;
}

DWORD WINAPI Control(DWORD code, DWORD, LPVOID, LPVOID) {
    if (code == SERVICE_CONTROL_STOP || code == SERVICE_CONTROL_SHUTDOWN) {
        Report(SERVICE_STOP_PENDING);
        SetEvent(g_stop);
    }
    return NO_ERROR;
}

void WINAPI ServiceMain(DWORD, LPWSTR*) {
    g_handle = RegisterServiceCtrlHandlerExW(kService, Control, nullptr);
    if (!g_handle) return;
    g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_wanted = Shared(L"D:(A;;GA;;;SY)(A;;0x100002;;;AU)", false);
    HANDLE mapping = Shared(L"D:(A;;GA;;;SY)(A;;GR;;;AU)", true);
    g_map = mapping ? (UsageMap*)MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(UsageMap)) : nullptr;
    if (g_stop && g_wanted && g_map) {
        Report(SERVICE_RUNNING);
        Run();
    } else {
        g_status.dwWin32ExitCode = GetLastError();
    }
    Report(SERVICE_STOPPED);
}

}

int main() {
    SERVICE_TABLE_ENTRYW table[] = {{(LPWSTR)kService, ServiceMain}, {nullptr, nullptr}};
    return StartServiceCtrlDispatcherW(table) ? 0 : 1;
}
