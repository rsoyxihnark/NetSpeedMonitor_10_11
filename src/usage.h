#pragma once

#include <windows.h>

const wchar_t kUsageMap[] = L"Global\\NetSpeedMonitorPrograms";
const wchar_t kUsageWanted[] = L"Global\\NetSpeedMonitorWanted";
const DWORD kUsageRows = 1024;
const DWORD kUsageStarts = 256;

struct UsageRow {
    ULONGLONG bytes;
    DWORD key;
    DWORD unused;
};

struct UsageStart {
    volatile LONG pid;
    wchar_t path[MAX_PATH];
};

struct UsageMap {
    UsageRow rows[kUsageRows];
    UsageStart starts[kUsageStarts];
};
