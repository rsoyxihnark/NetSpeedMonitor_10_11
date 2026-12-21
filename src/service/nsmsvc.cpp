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
// Valuable-Run-Lesson: while the Windows driver tdx is disabled (Start=4) this provider accepts the session without an error and never sends an event; tdx back at Start=1 and a restart of Windows bring them back.
const GUID kNetwork = {0x7dd42a49, 0x5329, 0x4832, {0x8d, 0xfd, 0x43, 0xd9, 0x79, 0x15, 0x3a, 0x88}};
const ULONGLONG kKeywords = 0x30;
const DWORD kIdle = 5000;

struct Properties {
    EVENT_TRACE_PROPERTIES base;
    wchar_t name[64];
};

SERVICE_STATUS_HANDLE g_handle = nullptr;
SERVICE_STATUS g_status = {SERVICE_WIN32_OWN_PROCESS, SERVICE_START_PENDING, 0, NO_ERROR, 0, 0, 0};
HANDLE g_stop = nullptr;
HANDLE g_wanted = nullptr;
UsageRow* g_rows = nullptr;
DWORD g_used = 0;

void Report(DWORD state) {
    g_status.dwCurrentState = state;
    g_status.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    g_status.dwWaitHint = state == SERVICE_RUNNING || state == SERVICE_STOPPED ? 0 : 5000;
    SetServiceStatus(g_handle, &g_status);
}

void Count(DWORD pid, DWORD size) {
    DWORD key = pid + 1;
    if (!key) return;
    if (g_used >= kUsageRows * 3 / 4) {
        ZeroMemory(g_rows, kUsageRows * sizeof(UsageRow));
        g_used = 0;
    }
    DWORD at = (pid >> 2) & (kUsageRows - 1);
    while (g_rows[at].key && g_rows[at].key != key) at = (at + 1) & (kUsageRows - 1);
    if (!g_rows[at].key) ++g_used;
    g_rows[at].bytes += size;
    g_rows[at].key = key;
}

void WINAPI OnEvent(PEVENT_RECORD record) {
    static const BYTE kLoopback[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    const BYTE* data = (const BYTE*)record->UserData;
    switch (record->EventHeader.EventDescriptor.Id) {
    case 10:
    case 11:
    case 42:
    case 43:
        if (record->UserDataLength < 12 || data[8] == 127) return;
        break;
    case 26:
    case 27:
    case 58:
    case 59:
        if (record->UserDataLength < 24 || !memcmp(data + 8, kLoopback, 16)) return;
        break;
    default:
        return;
    }
    DWORD values[2];
    memcpy(values, data, sizeof(values));
    Count(values[0], values[1]);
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
    props.base.BufferSize = 16;
    props.base.MaximumBuffers = 128;
    props.base.FlushTimer = 1;
    props.base.LoggerNameOffset = offsetof(Properties, name);
}

void Order(ULONG code) {
    Properties props;
    Prepare(props);
    ControlTraceW(0, kSession, &props.base, code);
}

bool Start(TRACEHANDLE& consumer, HANDLE& thread) {
    Order(EVENT_TRACE_CONTROL_STOP);
    Properties props;
    Prepare(props);
    TRACEHANDLE session = 0;
    if (StartTraceW(&session, kSession, &props.base) != ERROR_SUCCESS) return false;
    EVENT_TRACE_LOGFILEW log = {};
    log.LoggerName = (LPWSTR)kSession;
    log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    log.EventRecordCallback = OnEvent;
    bool enabled = EnableTraceEx2(session, &kNetwork, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION, kKeywords, 0, 0, nullptr) == ERROR_SUCCESS;
    consumer = enabled ? OpenTraceW(&log) : INVALID_PROCESSTRACE_HANDLE;
    thread = consumer != INVALID_PROCESSTRACE_HANDLE ? CreateThread(nullptr, 0, Consume, &consumer, 0, nullptr) : nullptr;
    if (thread) return true;
    if (consumer != INVALID_PROCESSTRACE_HANDLE) CloseTrace(consumer);
    Order(EVENT_TRACE_CONTROL_STOP);
    return false;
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
        while (WaitForMultipleObjects(2, both, FALSE, kIdle) == WAIT_OBJECT_0 + 1) Order(EVENT_TRACE_CONTROL_FLUSH);
        Order(EVENT_TRACE_CONTROL_STOP);
        CloseTrace(consumer);
        WaitForSingleObject(thread, 5000);
        CloseHandle(thread);
    }
}

HANDLE Shared(const wchar_t* sddl, bool mapping) {
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor, nullptr)) return nullptr;
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), descriptor, FALSE};
    HANDLE handle = mapping ? CreateFileMappingW(INVALID_HANDLE_VALUE, &attributes, PAGE_READWRITE, 0, kUsageRows * sizeof(UsageRow), kUsageMap) : CreateEventW(&attributes, FALSE, FALSE, kUsageWanted);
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
    g_rows = mapping ? (UsageRow*)MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, 0) : nullptr;
    if (g_stop && g_wanted && g_rows) {
        ZeroMemory(g_rows, kUsageRows * sizeof(UsageRow));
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
