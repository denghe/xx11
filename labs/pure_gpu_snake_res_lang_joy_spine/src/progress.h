#pragma once

#include "game.h"
#include <lmdb.h>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>

namespace snake {

struct LegacyBoard {
    Game header;
    uint cells[33 * 16];
};

template<class Board, uint Version>
struct SavedBoard {
    uint version = Version;
    uint serial = 0;
    uint next = 0;
    Board state{};
    uint checksum = 0;

    uint digest() const {
        const auto* bytes = reinterpret_cast<const unsigned char*>(this);
        uint hash = 2166136261u;
        for (size_t i = 0; i < offsetof(SavedBoard, checksum); ++i)
            hash = (hash ^ bytes[i]) * 16777619u;
        return hash;
    }

    bool valid() const {
        const auto& g = state.header;
        constexpr size_t count = sizeof(Board::cells) / sizeof(uint);
        if (version != Version || checksum != digest()) return false;
        if (next > HISTORY_LIMIT || g.undoCount > HISTORY_LIMIT || g.mode > ENDING) return false;
        if (g.head >= count || g.direction >= NONE || g.length > count || g.safety > 1) return false;
        if (g.stage < 1 || g.stage > STAGE_COUNT || g.treeCount > TREE_MAX) return false;
        for (uint i = 0; i < TREE_MAX; ++i)
            if (g.trees[i] >= count) return false;
        return true;
    }
};
using LegacyRecord = SavedBoard<LegacyBoard, 0x534e0001>;
using ProgressRecord = SavedBoard<GameState, 0x534e0003>;
// Version 0x534e0002 stored one tree centre where the stage block now sits, so
// its boards are nine cells shorter.
static const size_t STAGE_BLOCK = (TREE_MAX + 2) * sizeof(uint);
static_assert(sizeof(LegacyRecord) == 2592 && sizeof(ProgressRecord) == 2724);
static_assert(sizeof(ProgressRecord) - STAGE_BLOCK == 2688);

// A checkpoint can reference both old and new slots while the undo ring turns over.
inline bool decodeRecord(const void* bytes, size_t size, ProgressRecord& record) {
    if (size == sizeof(record)) {
        std::memcpy(&record, bytes, size);
        return record.valid();
    }
    if (size == sizeof(record) - STAGE_BLOCK) {
        // Rebuild the older layout: the stage block replaced a single tree centre,
        // and every field after it shifted by the size of that block.
        record = {};
        const auto* source = static_cast<const unsigned char*>(bytes);
        std::memcpy(&record.serial, source + sizeof(uint), sizeof(uint));
        std::memcpy(&record.next, source + 2 * sizeof(uint), sizeof(uint));
        const auto* board = source + 3 * sizeof(uint);
        auto* game = reinterpret_cast<unsigned char*>(&record.state.header);
        const size_t stageAt = offsetof(Game, stage);
        const size_t afterAt = offsetof(Game, treeSteps);
        const size_t oldHeader = sizeof(Game) - STAGE_BLOCK;
        std::memcpy(game, board, stageAt);
        uint center = 0;
        std::memcpy(&center, board + stageAt, sizeof(uint));
        std::memcpy(game + afterAt, board + stageAt + sizeof(uint), sizeof(Game) - afterAt);
        std::memcpy(record.state.cells, board + oldHeader, sizeof(record.state.cells));
        auto& g = record.state.header;
        g.stage = 1;
        g.treeCount = 1;
        g.treeTurn = 0;
        g.trees[0] = center < CELL_COUNT ? center : 0;
        for (uint i = 1; i < TREE_MAX; ++i) g.trees[i] = 0;
        // The old build had no stages, so a high level would clear every fixed
        // stage in a row. Start the campaign at its first goal instead; score,
        // length and board survive.
        const uint firstGoal = StageSheds(1) - 1;
        if (g.shedCount > firstGoal) g.shedCount = firstGoal;
        record.checksum = record.digest();
        return record.valid();
    }
    if (size != sizeof(LegacyRecord)) return false;
    LegacyRecord old;
    std::memcpy(&old, bytes, size);
    if (!old.valid()) return false;
    record = {};
    record.serial = old.serial;
    record.next = old.next;
    record.state.header = old.state.header;
    record.state.header.eatenCell = CELL_COUNT;
    // Preserve live ages. Insert a tenth skin age bit below the links and tags.
    for (size_t i = 0; i < sizeof(old.state.cells) / sizeof(uint); ++i) {
        uint v = old.state.cells[i];
        record.state.cells[i] = v < 0x10000000u ? v : (v & 511u) | ((v & ~511u) << 1);
    }
    record.checksum = record.digest();
    return true;
}

// The default LMDB flags retain synchronous data and metadata commits.
class Progress {
    static constexpr uint capacity = HISTORY_LIMIT + 1;
    using Transaction = std::unique_ptr<MDB_txn, decltype(&mdb_txn_abort)>;
    std::unique_ptr<MDB_env, decltype(&mdb_env_close)> env{nullptr, mdb_env_close};
    mdb_size_t revision = 0;
    std::filesystem::path path;
    std::deque<GameState> history;
    ProgressRecord current{};
    bool loaded = false;
    bool failed = false;
    bool writable = false;
    bool parked = false;

    bool fail(const char* operation, int code) {
        std::fprintf(stderr, "Progress %s failed: %s (%d), path=%s\n", operation, mdb_strerror(code), code, path.string().c_str());
        failed = true;
        return false;
    }

    // Recovery rejects a save silently; the reason is needed to tell a corrupt
    // file apart from a lock or layout problem.
    bool fail(const char* reason) {
        std::fprintf(stderr, "Progress %s, path=%s\n", reason, path.string().c_str());
        failed = true;
        return false;
    }

    // An unreadable save must not block play forever: keep the bytes under a new
    // name and let the next load start a clean session.
    bool park(const std::filesystem::path& file) {
        std::error_code ec;
        std::time_t now = std::time(nullptr);
        std::tm local{};
        localtime_s(&local, &now);
        char stamp[32]{};
        std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
        const std::string suffix = ".unreadable-" + std::string(stamp);
        auto target = file;
        target += suffix;
        std::filesystem::rename(file, target, ec);
        if (ec) {
            std::fprintf(stderr, "Progress cannot set aside %s: %s\n", file.string().c_str(), ec.message().c_str());
            return false;
        }
        std::fprintf(stderr, "Progress kept the unreadable save as %s\n", target.string().c_str());
        // The legacy mirror must not resurrect the same progress afterwards.
        auto legacy = file;
        legacy.replace_extension(".bin");
        std::error_code skip;
        if (std::filesystem::exists(legacy, skip)) {
            auto legacyTarget = legacy;
            legacyTarget += suffix;
            std::filesystem::rename(legacy, legacyTarget, skip);
        }
        return true;
    }

    Transaction begin(unsigned flags, MDB_dbi& db) {
        MDB_txn* raw = nullptr;
        if (!env) return {nullptr, mdb_txn_abort};
        const int beginError = mdb_txn_begin(env.get(), nullptr, flags, &raw);
        if (beginError) { fail("transaction", beginError); return {nullptr, mdb_txn_abort}; }
        Transaction txn(raw, mdb_txn_abort);
        const int dbError = mdb_dbi_open(raw, nullptr, 0, &db);
        if (dbError) { fail("database", dbError); txn.reset(); }
        return txn;
    }

    // Validate the checkpoint and all referenced boards in one read snapshot.
    template<class Read>
    bool recover(Read read) {
        ProgressRecord roots[2];
        bool valid[2]{};
        for (uint i = 0; i < 2; ++i) valid[i] = read(i, roots[i]);
        uint newest = valid[1] && (!valid[0] || roots[1].serial > roots[0].serial) ? 1 : 0;
        for (uint index : {newest, 1u - newest}) {
            if (!valid[index]) continue;
            const auto& root = roots[index];
            std::deque<GameState> prior;
            for (uint i = 1; i <= root.state.header.undoCount; ++i) {
                ProgressRecord past;
                uint slot = (root.next + capacity - i) % capacity;
                if (!read(2 + slot, past)) break;
                prior.push_front(past.state);
            }
            if (prior.size() != root.state.header.undoCount) continue;
            history.swap(prior);
            current = root;
            loaded = true;
            stopMotion();
            // Show the controls before resuming an unfinished game.
            if (current.state.header.mode == PLAYING) current.state.header.mode = PAUSED;
            return true;
        }
        return false;
    }

    bool commit(size_t count) {
        MDB_dbi db{};
        auto txn = begin(0, db);
        // A second running game must not overwrite a newer branch.
        if (!txn) return false;
        if (mdb_txn_id(txn.get()) != revision + 1) return fail("revision", MDB_BAD_TXN);
        auto put = [&](uint slot, ProgressRecord record) {
            // The unobstructed view is session-local. Keep existing saves compatible.
            if (ClockFrozen(record.state.header.mode)) record.state.header.mode = PAUSED;
            record.checksum = record.digest();
            MDB_val key{sizeof(slot), &slot}, data{sizeof(record), &record};
            return mdb_put(txn.get(), db, &key, &data, 0) == MDB_SUCCESS;
        };
        for (size_t i = 0; i < count; ++i) {
            ProgressRecord past;
            past.state = history[history.size() - 1 - i];
            uint slot = (current.next + capacity - 1 - uint(i)) % capacity;
            if (!put(2 + slot, past)) return false;
        }
        ProgressRecord root = current;
        ++root.serial;
        if (!put(root.serial % 2, root) || mdb_txn_commit(txn.release())) return false;
        current = root;
        ++revision;
        return true;
    }

    void save(bool push) {
        if (push) current.next = (current.next + 1) % capacity;
        // After a failed transaction, publish the entire in-memory branch.
        failed = !writable || !commit(failed ? history.size() : size_t(push));
    }

    void stopMotion() {
        auto& g = current.state.header;
        g.elapsedUnits = g.moving = g.turnState = g.soundEvents = 0;
        g.popupCursor = g.eatenMs = g.lostMs = 0;
        g.eatenCell = CELL_COUNT;
        g.undoCount = uint(history.size());
    }

public:
    explicit Progress(std::filesystem::path file) : path(std::move(file)) {}
    bool error() const { return failed; }
    const GameState& state() const { return current.state; }

    bool load() {
        env.reset();
        loaded = writable = false;
        failed = true;
        history.clear();
        current = {};
        if (path.empty()) return false;
        std::error_code ec;
        if (std::filesystem::is_directory(path, ec)) path /= "data.mdb";
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) return fail("cannot create the save folder");
        MDB_env* raw = nullptr;
        if (mdb_env_create(&raw)) return fail("cannot create the environment");
        env.reset(raw);
        const auto name = path.u8string();
        const int mapError = mdb_env_set_mapsize(raw, 32u << 20);
        if (mapError) return fail("set map size", mapError);
        const int openError = mdb_env_open(raw, reinterpret_cast<const char*>(name.c_str()), MDB_NOSUBDIR, 0600);
        if (openError) {
            // A file that is not a save at all is set aside instead of blocking.
            if ((openError == MDB_INVALID || openError == MDB_VERSION_MISMATCH) && !parked) {
                env.reset();
                parked = true;
                if (park(path)) return load();
            }
            return fail("open", openError);
        }

        MDB_dbi db{};
        auto txn = begin(MDB_RDONLY, db);
        if (!txn) return false;
        revision = mdb_txn_id(txn.get());
        MDB_stat stats{};
        if (mdb_stat(txn.get(), db, &stats)) return fail("cannot read database stats");
        if (stats.ms_entries) {
            if (!recover([&](uint slot, ProgressRecord& record) {
                MDB_val key{sizeof(slot), &slot}, data{};
                return !mdb_get(txn.get(), db, &key, &data) && decodeRecord(data.mv_data, data.mv_size, record);
            })) {
                if (!parked) {
                    txn.reset();
                    env.reset();
                    parked = true;
                    if (park(path)) return load();
                }
                return fail("has no recoverable checkpoint");
            }
            writable = true;
            failed = false;
            return true;
        }
        txn.reset();
        auto legacy = path;
        legacy.replace_extension(".bin");
        if (std::filesystem::exists(legacy, ec)) {
            std::ifstream file(legacy, std::ios::binary);
            if (!file) return fail("cannot open the legacy save");
            if (!recover([&](uint slot, ProgressRecord& record) {
                file.clear();
                LegacyRecord old;
                file.seekg(slot * sizeof(old));
                return file.read(reinterpret_cast<char*>(&old), sizeof(old)) && decodeRecord(&old, sizeof(old), record);
            })) {
                if (!parked) {
                    txn.reset();
                    env.reset();
                    parked = true;
                    if (park(legacy)) return load();
                }
                return fail("has no recoverable legacy checkpoint");
            }
            writable = true;
            failed = !commit(history.size());
            return true;
        }
        if (ec) return fail("cannot probe the legacy save");
        writable = true;
        failed = false;
        return false;
    }

    void observe(const GameState& state) {
        const auto& g = state.header;
        const auto& last = current.state.header;
        bool reset = !loaded || (g.soundEvents & SOUND_RESET) || g.stage != last.stage ||
                     ((last.mode == LOST || last.mode == ENDING || last.mode == WON) &&
                      g.mode == PLAYING);
        bool push = !reset && g.head != last.head;
        if (!reset && !push && g.mode == last.mode && g.safety == last.safety) return;
        if (reset) history.clear();
        if (push) {
            history.push_back(current.state);
            if (history.size() > HISTORY_LIMIT) history.pop_front();
        }
        loaded = true;
        current.state = state;
        current.state.header.undoCount = uint(history.size());
        save(push);
    }

    bool undo() {
        if (history.empty()) return false;
        auto& g = current.state.header;
        uint best = g.best, safety = g.safety;
        current.state = history.back();
        history.pop_back();
        current.next = (current.next + capacity - 1) % capacity;
        g.best = best;
        g.safety = safety;
        g.mode = FROZEN;
        stopMotion();
        save(false);
        return true;
    }
};

} // namespace snake
