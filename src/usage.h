#pragma once

#include <windows.h>

const wchar_t kUsageMap[] = L"Global\\NetSpeedMonitorTotals";
const wchar_t kUsageWanted[] = L"Global\\NetSpeedMonitorWanted";
const DWORD kUsageRows = 1024;

struct UsageRow {
    ULONGLONG bytes;
    DWORD key;
    DWORD unused;
};
