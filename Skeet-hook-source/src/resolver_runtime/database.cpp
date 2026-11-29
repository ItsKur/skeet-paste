#include "skeet/resolver_runtime/database.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>
#include <ctime>
#include <cmath>
#include <windows.h>

namespace skeet::resolver_runtime {
namespace {
constexpr std::uint32_t format_version = 2;
// Tied to the recovered engine/animation ABI; bump when its observations change.
constexpr std::uint32_t build_version = 0x43414F3Cu;
constexpr std::uint64_t expiry = 30ull * 24 * 60 * 60;
constexpr std::uint32_t capacity = 1024;
struct Header { std::uint32_t magic = 0x52534C56, version = format_version,
    build = build_version, record_size = sizeof(PlayerMemory), count = 0;
    std::uint64_t checksum = 14695981039346656037ull;
};
std::uint64_t hash_record(std::uint64_t hash, const PlayerMemory& p) noexcept {
    const auto* bytes = reinterpret_cast<const unsigned char*>(&p);
    for (std::size_t i = 0; i < sizeof p; ++i) { hash ^= bytes[i]; hash *= 1099511628211ull; }
    return hash;
}
bool fresh(std::uint64_t stamp, std::uint64_t now) noexcept {
    return stamp && stamp <= now && now - stamp <= expiry;
}
bool valid(const PlayerMemory& p, std::uint64_t now) noexcept {
    if (!valid_steam_identity(p.identity) || !fresh(p.updated, now)) return false;
    const auto finite = [](const auto& data) {
        return std::all_of(data.begin(), data.end(), [](float f) { return std::isfinite(f) && f >= 0 && f < 1e8f; });
    };
    for (const auto& s : p.signatures) {
        if (s.used > 1) return false;
        if (!s.used) continue;
        if (s.signature >= unsigned(AntiAim::count) * 4 || !fresh(s.updated, now) ||
            !finite(s.signal_hits) || !finite(s.signal_misses) || !finite(s.agreement) ||
            !finite(s.disagreement) || !finite(s.mode_hits) || !finite(s.mode_misses)) return false;
        for (const auto& e : s.states)
            if (!finite(e.hits) || !finite(e.misses) || !finite(e.brute_hits) || !finite(e.brute_misses)) return false;
    }
    return true;
}
struct Database {
    std::mutex mutex;
    std::condition_variable wake;
    std::map<std::uint64_t, PlayerMemory> players;
    std::thread worker;
    std::filesystem::path path;
    bool stop = false, ready = false, dirty = false;
    std::atomic<std::uint64_t> loaded{0}, saved{0}, dropped{0}, failed{0};
    void prune(std::uint64_t now) {
        for (auto i = players.begin(); i != players.end();)
            if (!fresh(i->second.updated, now)) i = players.erase(i); else ++i;
        while (players.size() > capacity) {
            auto oldest = std::min_element(players.begin(), players.end(),
                [](const auto& a, const auto& b) { return a.second.updated < b.second.updated; });
            players.erase(oldest);
        }
    }
    void read() {
        std::ifstream file(path, std::ios::binary);
        if (!file) return;
        Header h;
        if (!file.read(reinterpret_cast<char*>(&h), sizeof h) || h.magic != Header{}.magic ||
            h.version != format_version || h.build != build_version || h.record_size != sizeof(PlayerMemory) ||
            h.count > capacity) { ++failed; return; }
        std::map<std::uint64_t, PlayerMemory> restored;
        const auto now = std::uint64_t(std::time(nullptr));
        auto checksum = Header{}.checksum;
        for (unsigned i = 0; i < h.count; ++i) {
            PlayerMemory p{};
            if (!file.read(reinterpret_cast<char*>(&p), sizeof p)) { ++failed; return; }
            checksum = hash_record(checksum, p);
            if (!valid(p, now)) continue;
            // Session times are never meaningful across processes.
            for (auto& s : p.signatures) for (auto& e : s.states) e.recency = {};
            restored[p.identity] = p;
        }
        if (checksum != h.checksum || file.peek() != std::char_traits<char>::eof()) { ++failed; return; }
        std::lock_guard lock(mutex);
        loaded = restored.size(); players = std::move(restored);
    }
    void write(const std::map<std::uint64_t, PlayerMemory>& snapshot) {
        auto temporary = path; temporary += L".tmp";
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            Header h; h.count = std::uint32_t(snapshot.size());
            for (const auto& [id, p] : snapshot) h.checksum = hash_record(h.checksum, p);
            file.write(reinterpret_cast<const char*>(&h), sizeof h);
            for (const auto& [id, p] : snapshot) file.write(reinterpret_cast<const char*>(&p), sizeof p);
            file.flush();
            if (!file) { ++failed; return; }
        }
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            ++failed; return;
        }
        ++saved;
    }
    void run() noexcept {
        try {
            read();
            std::unique_lock lock(mutex);
            ready = true;
            for (;;) {
                wake.wait_for(lock, std::chrono::seconds(5), [&] { return stop; });
                if (dirty) {
                    prune(std::uint64_t(std::time(nullptr)));
                    auto snapshot = players;
                    dirty = false;
                    lock.unlock(); write(snapshot); lock.lock();
                }
                if (stop) break;
            }
        } catch (...) { ++failed; }
    }
    ~Database() { shutdown(); }
    void shutdown() noexcept {
        { std::lock_guard lock(mutex); stop = true; }
        wake.notify_one();
        if (worker.joinable()) worker.join();
    }
};
Database database;
}
void database_start(const std::filesystem::path& path) noexcept {
    try {
        if (database.worker.joinable() || path.empty()) return;
        { std::lock_guard lock(database.mutex); database.players.clear(); database.dirty = false; }
        database.path = path;
        database.stop = false; database.ready = false;
        database.loaded = 0;
        database.worker = std::thread([] { database.run(); });
    } catch (...) { ++database.failed; }
}
void database_stop() noexcept { database.shutdown(); }
bool database_load(std::uint64_t id, PlayerMemory& destination) noexcept {
    std::unique_lock lock(database.mutex, std::try_to_lock);
    if (!lock || !database.ready) return false;
    if (const auto i = database.players.find(id); i != database.players.end()) {
        destination = i->second;
        for (auto& signature : destination.signatures)
            for (auto& state : signature.states) state.recency = {};
    }
    return true;
}
void database_save(const PlayerMemory& source) noexcept {
    if (!valid_steam_identity(source.identity)) return;
    try {
        std::unique_lock lock(database.mutex, std::try_to_lock);
        if (!lock || !database.ready) { ++database.dropped; return; }
        database.players[source.identity] = source;
        database.prune(std::uint64_t(std::time(nullptr)));
        database.dirty = true;
    } catch (...) { ++database.failed; }
}
DatabaseHealth database_health() noexcept {
    return {database.loaded.load(), database.saved.load(), database.dropped.load(), database.failed.load()};
}
} // namespace skeet::resolver_runtime
