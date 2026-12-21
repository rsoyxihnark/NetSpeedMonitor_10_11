#pragma once

#include <windows.h>

const wchar_t kUsageMap[] = L"Global\\NetSpeedMonitorUsage";
const wchar_t kUsageWanted[] = L"Global\\NetSpeedMonitorWanted";
const DWORD kUsageRows = 512;

struct UsageRow {
    DWORD pid;
    DWORD sent;
    DWORD recv;
};

struct UsageMap {
    volatile LONG sequence;
    DWORD tick;
    DWORD span;
    DWORD count;
    UsageRow rows[kUsageRows];
};
