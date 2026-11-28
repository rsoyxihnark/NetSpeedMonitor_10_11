#include "nsm.h"
#include "sqlite3.h"

namespace {

std::string Utf8(const std::wstring& text) {
    int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string out(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), &out[0], size, nullptr, nullptr);
    return out;
}

std::wstring Wide(const unsigned char* text) {
    if (!text) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, (const char*)text, -1, nullptr, 0);
    std::wstring out(size > 0 ? size - 1 : 0, L'\0');
    if (size > 1) MultiByteToWideChar(CP_UTF8, 0, (const char*)text, -1, &out[0], size);
    return out;
}

class Statement {
public:
    Statement(sqlite3* db, const char* sql) {
        if (db) sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr);
    }
    ~Statement() { sqlite3_finalize(stmt); }
    bool Valid() const { return stmt != nullptr; }
    Statement& Bind(int index, int value) {
        sqlite3_bind_int(stmt, index, value);
        return *this;
    }
    Statement& Bind(int index, double value) {
        sqlite3_bind_int64(stmt, index, (sqlite3_int64)(value + 0.5));
        return *this;
    }
    Statement& Bind(int index, const std::string& value) {
        sqlite3_bind_text(stmt, index, value.c_str(), (int)value.size(), SQLITE_TRANSIENT);
        return *this;
    }
    bool Row() { return stmt && sqlite3_step(stmt) == SQLITE_ROW; }
    bool Run() { return stmt && sqlite3_step(stmt) == SQLITE_DONE; }
    int Int(int column) { return sqlite3_column_int(stmt, column); }
    double Number(int column) { return sqlite3_column_double(stmt, column); }
    std::wstring Text(int column) { return Wide(sqlite3_column_text(stmt, column)); }

private:
    sqlite3_stmt* stmt = nullptr;
};

}

Database& AppDatabase() {
    static Database database;
    return database;
}

bool Database::Exec(const char* sql) {
    return db && sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

bool Database::Open() {
    const std::wstring& wanted = AppSettings().Text(TrafficDatabase);
    if (db && wanted == path) return true;
    Close();
    path = wanted;
    if (path.empty()) {
        status = L"-";
        return false;
    }
    if (sqlite3_open16(path.c_str(), &db) != SQLITE_OK) {
        status = db ? (const wchar_t*)sqlite3_errmsg16(db) : L"-";
        Close();
        return false;
    }
    sqlite3_busy_timeout(db, 2000);
    if (!Exec("CREATE TABLE IF NOT EXISTS interfaces (id INTEGER PRIMARY KEY autoincrement, name TEXT);") ||
        !Exec("CREATE TABLE IF NOT EXISTS traffic (if INTEGER, y INTEGER, m INTEGER, d INTEGER, sent INTEGER, recv INTEGER);")) {
        status = (const wchar_t*)sqlite3_errmsg16(db);
        Close();
        return false;
    }
    status = L"OK";
    return true;
}

void Database::Close() {
    if (db) sqlite3_close(db);
    db = nullptr;
    path.clear();
}

int Database::InterfaceId(const std::wstring& name, bool create) {
    std::string utf8 = Utf8(name);
    {
        Statement find(db, "SELECT id FROM interfaces WHERE name=? LIMIT 1;");
        find.Bind(1, utf8);
        if (find.Row()) return find.Int(0);
    }
    if (!create) return -1;
    Statement insert(db, "INSERT INTO interfaces VALUES (NULL, ?);");
    insert.Bind(1, utf8);
    return insert.Run() ? (int)sqlite3_last_insert_rowid(db) : -1;
}

bool Database::Add(const std::wstring& name, int year, int month, int day, double sent, double recv, bool replace) {
    if (!Open()) return false;
    int id = InterfaceId(name, true);
    if (id < 0) return false;
    Statement update(db, replace ? "UPDATE traffic SET sent=?, recv=? WHERE if=? AND y=? AND m=? AND d=?;" : "UPDATE traffic SET sent=sent+?, recv=recv+? WHERE if=? AND y=? AND m=? AND d=?;");
    update.Bind(1, sent).Bind(2, recv).Bind(3, id).Bind(4, year).Bind(5, month).Bind(6, day);
    if (!update.Run()) return false;
    if (sqlite3_changes(db) > 0) return true;
    Statement insert(db, "INSERT INTO traffic VALUES (?, ?, ?, ?, ?, ?);");
    insert.Bind(1, id).Bind(2, year).Bind(3, month).Bind(4, day).Bind(5, sent).Bind(6, recv);
    return insert.Run();
}

bool Database::Totals(const std::wstring& name, int year, int month, int day, double& sent, double& recv) {
    sent = recv = 0;
    if (!Open()) return false;
    int id = InterfaceId(name, false);
    if (id < 0) return true;
    Statement query(db, day ? "SELECT SUM(sent), SUM(recv) FROM traffic WHERE if=? AND y=? AND m=? AND d=?;" : "SELECT SUM(sent), SUM(recv) FROM traffic WHERE if=? AND y=? AND m=?;");
    query.Bind(1, id).Bind(2, year).Bind(3, month);
    if (day) query.Bind(4, day);
    if (!query.Row()) return false;
    sent = query.Number(0);
    recv = query.Number(1);
    return true;
}

std::vector<TrafficRow> Database::Rows(const std::wstring& name, bool byMonth) {
    std::vector<TrafficRow> rows;
    if (!Open()) return rows;
    int id = InterfaceId(name, false);
    if (id < 0) return rows;
    Statement query(db, byMonth ? "SELECT y, m, 0, SUM(sent), SUM(recv) FROM traffic WHERE if=? GROUP BY y, m ORDER BY y DESC, m DESC;" : "SELECT y, m, d, sent, recv FROM traffic WHERE if=? ORDER BY y DESC, m DESC, d DESC;");
    query.Bind(1, id);
    while (query.Row()) rows.push_back({name, query.Int(0), query.Int(1), query.Int(2), query.Number(3), query.Number(4)});
    return rows;
}

std::vector<TrafficRow> Database::AllRows() {
    std::vector<TrafficRow> rows;
    if (!Open()) return rows;
    Statement query(db, "SELECT interfaces.name, y, m, d, sent, recv FROM traffic JOIN interfaces ON interfaces.id = traffic.if ORDER BY interfaces.name, y, m, d;");
    while (query.Row()) rows.push_back({query.Text(0), query.Int(1), query.Int(2), query.Int(3), query.Number(4), query.Number(5)});
    return rows;
}

bool Database::Clear() {
    if (!Open()) return false;
    return Exec("DELETE FROM traffic;") && Exec("DELETE FROM interfaces;");
}

bool Database::Begin() {
    return Open() && Exec("BEGIN;");
}

bool Database::Commit() {
    return Exec("COMMIT;");
}

std::wstring DatabaseStatus() {
    if (!AppSettings().Int(TrafficEnable)) return L"-";
    AppDatabase().Open();
    return AppDatabase().Status();
}
