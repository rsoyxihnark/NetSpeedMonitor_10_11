#include "../src/nsm.h"
#include <cstdio>

HINSTANCE g_module = nullptr;
const CLSID CLSID_NetSpeedMonitor = {};
void ModuleLock() {}
void ModuleUnlock() {}
void RefreshBand() {}

namespace {

int g_failures = 0;

void Expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}

}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    g_module = GetModuleHandleW(nullptr);
    Settings& settings = AppSettings();
    settings.Load();
    settings.SetText(TrafficDatabase, argv[1]);
    DeleteFileW(argv[1]);
    Database& db = AppDatabase();
    Expect(db.Open() && db.Status() == L"OK", "open creates the schema");
    const std::wstring name = L"Adapter \"quoted\" O'Brien";
    Expect(db.Add(name, 2025, 11, 30, 1000, 2000, false), "add inserts a day");
    Expect(db.Add(name, 2025, 11, 30, 500, 500, false), "add sums into the same day");
    Expect(db.Add(name, 2026, 11, 1, 100, 200, false), "add a day a year later in the same month");
    Expect(db.Add(name, 2026, 11, 2, 7, 9, false), "add a second day");
    double sent = 0, recv = 0;
    Expect(db.Totals(name, 2025, 11, 30, sent, recv) && sent == 1500 && recv == 2500, "day totals add up");
    Expect(db.Totals(name, 2026, 11, 0, sent, recv) && sent == 107 && recv == 209, "month totals stay within the year");
    Expect(db.Add(name, 2026, 11, 2, 1, 1, true) && db.Totals(name, 2026, 11, 2, sent, recv) && sent == 1 && recv == 1, "replace overwrites a day");
    std::vector<TrafficRow> months = db.Rows(name, true);
    Expect(months.size() == 2 && months[0].year == 2026 && months[1].year == 2025, "month view keeps years apart, newest first");
    std::vector<TrafficRow> days = db.Rows(name, false);
    Expect(days.size() == 3 && days[0].day == 2 && days[2].day == 30, "day view lists every day, newest first");
    Expect(db.AllRows().size() == 3 && db.AllRows()[0].name == name, "all rows carry the interface name");
    Expect(db.Totals(L"missing", 2026, 11, 0, sent, recv) && sent == 0, "unknown interface totals are zero");
    Expect(db.Clear() && db.AllRows().empty(), "clear empties the database");
    db.Close();
    printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
