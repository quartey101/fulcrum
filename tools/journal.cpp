#include "journal.hpp"

#include <sqlite3.h>
#include <zlib.h>

#include <bit>
#include <cstring>
#include <sstream>
#include <stdexcept>

namespace fulcrum {
Request decode(const Frame& bytes) {
    if (bytes[0] != 1) throw std::runtime_error("bad request version");
    auto get = [&](unsigned index, unsigned width) {
        std::uint64_t value = 0;
        while (width--) value = (value << 8) | bytes[index++];
        return value;
    };
    return {static_cast<Action>(bytes[1]),         static_cast<std::uint16_t>(get(2, 2)),
            static_cast<std::uint32_t>(get(4, 4)), get(8, 8),
            std::bit_cast<Price>(get(16, 8)),      static_cast<Qty>(get(24, 4))};
}

namespace {
void check(int result, sqlite3* db) {
    if (result != SQLITE_OK)
        throw std::runtime_error(db ? sqlite3_errmsg(db) : "database open failed");
}
void require(bool ok) {
    if (!ok) throw std::runtime_error("invalid or incompatible exchange state");
}
struct Statement {
    sqlite3* db;
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt{nullptr, sqlite3_finalize};
    Statement(sqlite3* connection, const char* sql) : db(connection) {
        sqlite3_stmt* raw = nullptr;
        check(sqlite3_prepare_v2(db, sql, -1, &raw, nullptr), db);
        stmt.reset(raw);
    }
    void bind(int slot, sqlite3_int64 value) {
        check(sqlite3_bind_int64(stmt.get(), slot, value), db);
    }
    void bind_blob(int slot, std::string_view data) {
        check(sqlite3_bind_blob64(stmt.get(), slot, data.data(), data.size(), SQLITE_TRANSIENT),
              db);
    }
    bool row() {
        auto rc = sqlite3_step(stmt.get());
        if (rc == SQLITE_ROW) return true;
        if (rc != SQLITE_DONE) check(rc, db);
        return false;
    }
    sqlite3_int64 integer(int column) const {
        require(sqlite3_column_type(stmt.get(), column) == SQLITE_INTEGER);
        return sqlite3_column_int64(stmt.get(), column);
    }
    std::string_view bytes(int column) const {
        auto data = static_cast<const char*>(sqlite3_column_blob(stmt.get(), column));
        require(data != nullptr);
        return {data, static_cast<std::size_t>(sqlite3_column_bytes(stmt.get(), column))};
    }
};

sqlite3_int64 checksum(sqlite3_int64 key, std::string_view data) {
    const auto prefix = std::to_string(key) + "/";
    auto sum =
        crc32(0, reinterpret_cast<const Bytef*>(prefix.data()), static_cast<uInt>(prefix.size()));
    return static_cast<sqlite3_int64>(
        crc32(sum, reinterpret_cast<const Bytef*>(data.data()), static_cast<uInt>(data.size())));
}

// A checkpoint preserves queue order including remaining iceberg display.
std::string encode(const std::vector<Order>& orders) {
    std::ostringstream text;
    text << orders.size() << '\n';
    for (const auto& o : orders)
        text << o.id << ' ' << (o.side == Side::Buy ? 'B' : 'S') << ' ' << o.price << ' ' << o.qty
             << ' ' << o.peak << ' ' << o.visible << '\n';
    return text.str();
}
std::vector<Order> parse(std::string_view data) {
    std::istringstream text{std::string(data)};
    std::size_t count{};
    require((text >> count) && count <= 8192);
    std::vector<Order> orders(count);
    for (auto& o : orders) {
        char side{};
        require((text >> o.id >> side >> o.price >> o.qty >> o.peak >> o.visible) &&
                (side == 'B' || side == 'S'));
        o.side = side == 'B' ? Side::Buy : Side::Sell;
    }
    require(encode(orders) == data);
    return orders;
}
}  // namespace

struct Journal::State {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> handle{nullptr, sqlite3_close};
    unsigned symbols, batch, interval;
    sqlite3_int64 applied = 0, saved = 0;
    sqlite3* db() const { return handle.get(); }
    void exec(const char* sql) { check(sqlite3_exec(db(), sql, nullptr, nullptr, nullptr), db()); }
    State(const char* file, unsigned n, unsigned width, unsigned every, ShardedExchange& engine)
        : symbols(n), batch(width), interval(every) {
        require(*file && std::string_view(file) != ":memory:" && interval > 0);
        sqlite3* raw = nullptr;
        auto rc = sqlite3_open_v2(file, &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
        handle.reset(raw);
        check(rc, db());
        exec("PRAGMA locking_mode=EXCLUSIVE; PRAGMA trusted_schema=OFF; BEGIN EXCLUSIVE;");
        bool fresh = false;
        {
            Statement tables(db(), "SELECT count(*) FROM sqlite_master");
            require(tables.row());
            fresh = tables.integer(0) == 0;
        }
        if (fresh) {
            exec(
                "CREATE TABLE meta(version INTEGER,symbols INTEGER,width INTEGER,saved INTEGER,tip "
                "INTEGER);"
                "CREATE TABLE books(symbol INTEGER PRIMARY KEY,payload BLOB,crc INTEGER);"
                "CREATE TABLE batches(ordinal INTEGER PRIMARY KEY,payload BLOB,crc INTEGER);");
            Statement init(db(), "INSERT INTO meta VALUES(1,?,?,0,0)");
            init.bind(1, n);
            init.bind(2, width);
            require(!init.row());
        }
        {
            Statement meta(db(), "SELECT version,symbols,width,saved,tip FROM meta");
            require(meta.row() && meta.integer(0) == 1 && meta.integer(1) == n &&
                    meta.integer(2) == width);
            saved = meta.integer(3);
            applied = meta.integer(4);
            require(saved >= 0 && saved <= applied && !meta.row());
        }
        exec("COMMIT; PRAGMA synchronous=FULL; PRAGMA fullfsync=ON;");
        {
            Statement mode(db(), "PRAGMA journal_mode=WAL");
            require(mode.row() && mode.bytes(0) == "wal");
        }
        {
            Statement validate(db(), "PRAGMA quick_check");
            require(validate.row() && validate.bytes(0) == "ok" && !validate.row());
        }
        Statement images(db(), "SELECT symbol,payload,crc FROM books ORDER BY symbol");
        unsigned count = 0;
        while (images.row()) {
            auto data = images.bytes(1);
            require(count < symbols && images.integer(0) == count &&
                    checksum(count, data) == images.integer(2));
            engine.restore(count++, parse(data));
        }
        require(count == (saved ? symbols : 0U));
        std::vector<Frame> frames(batch);
        std::vector<Request> requests(batch);
        std::vector<Reply> replies(batch);
        Statement log(db(), "SELECT ordinal,payload,crc FROM batches ORDER BY ordinal");
        auto current = saved;
        while (log.row()) {
            auto data = log.bytes(1);
            require(current < applied && log.integer(0) == current + 1 &&
                    data.size() == batch * sizeof(Frame) &&
                    log.integer(2) == checksum(current + 1, data));
            std::memcpy(frames.data(), data.data(), data.size());
            std::transform(frames.begin(), frames.end(), requests.begin(), decode);
            engine.process(requests, replies);
            ++current;
        }
        require(current == applied);
    }
};

Journal::Journal(const char* file, unsigned symbols, unsigned batch, unsigned interval,
                 ShardedExchange& engine)
    : state(std::make_unique<State>(file, symbols, batch, interval, engine)) {}
Journal::~Journal() = default;

void Journal::append(std::span<const Frame> frames) {
    auto& s = *state;
    require(frames.size() == s.batch && s.applied < INT64_MAX);
    auto id = s.applied + 1;
    std::string_view payload(reinterpret_cast<const char*>(frames.data()), frames.size_bytes());
    s.exec("BEGIN IMMEDIATE");
    Statement add(s.db(), "INSERT INTO batches VALUES(?,?,?)");
    add.bind(1, id);
    add.bind_blob(2, payload);
    add.bind(3, checksum(id, payload));
    require(!add.row());
    s.exec("UPDATE meta SET tip=tip+1; COMMIT;");
    s.applied = id;
}

void Journal::checkpoint(const ShardedExchange& engine, bool force) {
    auto& s = *state;
    if (s.saved == s.applied || (!force && s.applied - s.saved < s.interval)) return;
    s.exec("BEGIN IMMEDIATE; DELETE FROM books;");
    for (unsigned i = 0; i < s.symbols; ++i) {
        auto data = encode(engine.snapshot(i));
        Statement save(s.db(), "INSERT INTO books VALUES(?,?,?)");
        save.bind(1, i);
        save.bind_blob(2, data);
        save.bind(3, checksum(i, data));
        require(!save.row());
    }
    s.exec("UPDATE meta SET saved=tip; DELETE FROM batches; COMMIT;");
    s.saved = s.applied;
}
}  // namespace fulcrum
