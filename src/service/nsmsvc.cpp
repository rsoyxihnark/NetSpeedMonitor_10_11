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
const GUID kTcpip = {0x2f07e2ee, 0x15db, 0x40f1, {0x90, 0xef, 0x9d, 0x7b, 0xa2, 0x82, 0x18, 0x8a}};
const ULONGLONG kKeywords = 0x700000000ULL;
const ULONG kFilterEventId = 0x80000200;
const DWORD kSlots = 1024;
const DWORD kLinks = 16384;
const DWORD kLocal = 0xffffffff;
const DWORD kIdleSeconds = 5;
const USHORT kInet = 2;
const USHORT kInet6 = 23;

struct Slot {
    DWORD key;
    DWORD sent;
    DWORD recv;
};

struct Link {
    ULONGLONG tcb;
    DWORD pid;
};

struct IdFilter {
    BOOLEAN filterIn;
    UCHAR reserved;
    USHORT count;
    USHORT events[7];
};

struct Reader {
    const BYTE* at;
    const BYTE* end;

    bool Take(void* out, size_t size) {
        if ((size_t)(end - at) < size) return false;
        if (out) memcpy(out, at, size);
        at += size;
        return true;
    }

    bool Address(bool& loopback) {
        DWORD length = 0;
        if (!Take(&length, 4) || (size_t)(end - at) < length) return false;
        static const BYTE kLoopback[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
        USHORT family = length >= 2 ? *(const USHORT*)at : 0;
        loopback = (family == kInet && length >= 8 && at[4] == 127) || (family == kInet6 && length >= 24 && !memcmp(at + 8, kLoopback, 16));
        at += length;
        return true;
    }
};

struct Properties {
    EVENT_TRACE_PROPERTIES base;
    wchar_t name[64];
};

SERVICE_STATUS_HANDLE g_handle = nullptr;
SERVICE_STATUS g_status = {SERVICE_WIN32_OWN_PROCESS, SERVICE_START_PENDING, 0, NO_ERROR, 0, 0, 0};
HANDLE g_stop = nullptr;
HANDLE g_wanted = nullptr;
UsageMap* g_map = nullptr;
SRWLOCK g_lock = SRWLOCK_INIT;
Slot g_tables[2][kSlots];
Slot* g_live = g_tables[0];
Link g_links[kLinks];
DWORD g_linkCount = 0;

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

void Remember(ULONGLONG tcb, DWORD pid) {
    if (g_linkCount >= kLinks * 3 / 4) {
        ZeroMemory(g_links, sizeof(g_links));
        g_linkCount = 0;
    }
    for (DWORD probe = 0, at = (DWORD)(tcb >> 4) & (kLinks - 1); probe < kLinks; ++probe, at = (at + 1) & (kLinks - 1)) {
        Link& link = g_links[at];
        if (link.tcb && link.tcb != tcb) continue;
        if (!link.tcb) ++g_linkCount;
        link = {tcb, pid};
        return;
    }
}

bool Owner(ULONGLONG tcb, DWORD& pid) {
    for (DWORD probe = 0, at = (DWORD)(tcb >> 4) & (kLinks - 1); probe < kLinks && g_links[at].tcb; ++probe, at = (at + 1) & (kLinks - 1)) {
        if (g_links[at].tcb != tcb) continue;
        pid = g_links[at].pid;
        return pid != kLocal;
    }
    return false;
}

void WINAPI OnEvent(PEVENT_RECORD record) {
    if (!IsEqualGUID(record->EventHeader.ProviderId, kTcpip)) return;
    Reader data = {(const BYTE*)record->UserData, (const BYTE*)record->UserData + record->UserDataLength};
    USHORT id = record->EventHeader.EventDescriptor.Id;
    ULONGLONG tcb = 0;
    DWORD pid = 0;
    DWORD bytes = 0;
    bool local = false;
    bool remote = false;
    switch (id) {
    case 1074:
        if (data.Take(&tcb, 8) && data.Take(&bytes, 4) && Owner(tcb, pid)) Count(pid, bytes, false);
        break;
    case 1332:
        if (data.Take(&tcb, 8) && data.Take(nullptr, 8) && data.Take(&bytes, 4) && Owner(tcb, pid)) Count(pid, bytes, true);
        break;
    case 1169:
    case 1170:
        if (data.Take(nullptr, 12) && data.Take(&bytes, 4) && data.Address(local) && data.Address(remote) && data.Take(&pid, 4) && !remote) Count(pid, bytes, id == 1169);
        break;
    case 1017:
    case 1033:
        if (data.Address(local) && data.Address(remote) && data.Take(nullptr, 4) && data.Take(&pid, 4) && data.Take(nullptr, 4) && data.Take(&tcb, 8)) Remember(tcb, remote ? kLocal : pid);
        break;
    case 1300:
        if (data.Take(&tcb, 8) && data.Address(local) && data.Address(remote) && data.Take(nullptr, 4) && data.Take(&pid, 4)) Remember(tcb, remote ? kLocal : pid);
        break;
    }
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
    IdFilter ids = {TRUE, 0, 7, {1017, 1033, 1074, 1169, 1170, 1300, 1332}};
    EVENT_FILTER_DESCRIPTOR filter = {(ULONGLONG)(ULONG_PTR)&ids, sizeof(ids), kFilterEventId};
    ENABLE_TRACE_PARAMETERS params = {};
    params.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
    params.EnableFilterDesc = &filter;
    params.FilterDescCount = 1;
    result = EnableTraceEx2(session, &kTcpip, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION, kKeywords, 0, 0, &params);
    if (result != ERROR_SUCCESS) result = EnableTraceEx2(session, &kTcpip, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION, kKeywords, 0, 0, nullptr);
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
        ZeroMemory(g_links, sizeof(g_links));
        g_linkCount = 0;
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
