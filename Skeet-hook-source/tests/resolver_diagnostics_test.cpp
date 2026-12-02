#include <cstdio>
#include <fstream>
#include <string>
#include <iostream>
#include <thread>
#include <array>
#include <filesystem>
#include <set>
#if __has_include("skeet/rage/resolver_diagnostics.hpp")
#include "skeet/rage/resolver_diagnostics.hpp"
#include "skeet/events/game_events.hpp"
namespace {
struct HurtEvent : skeet::events::GameEventReader {
    std::uint32_t attacker = 4, victim = 2;
    bool read(std::uint32_t key, skeet::events::FieldType type,
              skeet::events::FieldValue& value) override {
        using namespace skeet::events;
        if (type == FieldType::string && key == event_hash("weapon")) {
            value.string = "ssg08";
            return false;
        }
        if (type != FieldType::integer)
            return true;
        if (key == event_hash("userid"))
            value.integer = victim;
        else if (key == event_hash("attacker"))
            value.integer = attacker;
        else if (key == event_hash("dmg_health"))
            value.integer = 92;
        else if (key == event_hash("hitgroup"))
            value.integer = 3;
        else
            return true;
        return false;
    }
};
struct PlayerIndices : skeet::events::EventPlayerIndices {
    std::int32_t player_for_user_id(std::uint32_t id) override { return std::int32_t(id); }
    std::int32_t local_player_index() override { return 2; }
};
std::string readAll(const char* path) {
    std::ifstream f(path);
    return std::string((std::istreambuf_iterator<char>(f)), {});
}
bool contains(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}
}
int main() {
    using namespace skeet::rage;
    namespace fs = std::filesystem;
    const fs::path root = "build/skeet-proton/resolver-v2-transport-fixture";
    fs::create_directories(root);
    fs::current_path(root);
    // Clean every segment of every file this test writes.
    for (const auto& entry : fs::directory_iterator(".")) {
        const auto name = entry.path().filename().string();
        if (name.rfind("diagnostic-", 0) == 0) fs::remove(entry.path());
    }

    if (diagnostic_active()) {
        std::cerr << "FAIL diagnostics unexpectedly active without opt-in\n";
        return 34;
    }
    // --- multi-segment retention -------------------------------------------
    // 4 KiB cap, keep 6 segments. 1500 short lines must rotate repeatedly.
    diagnostic_start("diagnostic-fixture.log", 4096, 6);
    if (!diagnostic_active()) {
        std::cerr << "FAIL diagnostics did not become active\n";
        return 35;
    }
    for (int i = 0; i < 1500; ++i) diagnostic("HISTORY", false, "cmd=%d synthetic=1", i);
    HurtEvent hurt;
    PlayerIndices players;
    skeet::events::GameEventState event_state{true, false, {}};
    {
        const DiagnosticContext context(1499, 0);
        skeet::events::player_hurt(event_state, hurt, players);
    }
    if (!event_state.feedback.empty()) {
        std::cerr << "FAIL incoming hurt reached the outgoing feedback queue\n";
        return 36;
    }
    hurt.attacker = 2;
    hurt.victim = 4;
    event_state.has_pending_shots = true;
    skeet::events::player_hurt(event_state, hurt, players);
    if (event_state.feedback.size() != 1 || event_state.feedback.front().payload[0] != 4 ||
        event_state.feedback.front().payload[2] != 92) {
        std::cerr << "FAIL outgoing hurt lost its shot feedback\n";
        return 37;
    }
    diagnostic("FIRE", true, "id=1 orig_cmd=1499 synthetic=1");
    diagnostic("SHOT_LAYER6", false, "id=1 orig_cmd=1499 synthetic=1");
    diagnostic("LAYER6", false, "sim=1 synthetic=1");
    diagnostic_flush();
    auto h = diagnostic_health();
    if (!h.written || h.failed) {
        std::cerr << "FAIL baseline health written=" << h.written
                  << " failed=" << h.failed << "\n";
        return 1;
    }
    // The point of the larger ring: a 1500-line burst must NOT evict anything.
    if (h.overwritten) {
        std::cerr << "FAIL 1500-line burst overwrote " << h.overwritten
                  << " queued lines; ring is too small\n";
        return 2;
    }
    if (!h.segments || h.segments != 6) {
        std::cerr << "FAIL segments reported as " << h.segments << ", expected 6\n";
        return 6;
    }
    if (h.pending) {
        std::cerr << "FAIL pending=" << h.pending << " after flush\n";
        return 7;
    }
    if (!h.bytes) {
        std::cerr << "FAIL bytes counter not tracked\n";
        return 8;
    }
    // The shot mirror must exist and must hold the FIRE line but not HISTORY.
    const std::string shots = readAll("diagnostic-fixture-shots.log");
    if (!contains(shots, "ctx_cmd=1499 ctx_target=0 attacker=4 victim=2 damage=92")) {
        std::cerr << "FAIL incoming hurt without a pending shot missing from diagnostic mirror\n";
        return 38;
    }
    if (!contains(shots, "FIRE")) {
        std::cerr << "FAIL shot mirror missing FIRE\n";
        return 9;
    }
    if (!contains(shots, "SHOT_LAYER6 ")) {
        std::cerr << "FAIL shot mirror missing SHOT_LAYER6\n";
        return 31;
    }
    if (contains(shots, "] LAYER6 ")) {
        std::cerr << "FAIL shot mirror leaked per-record LAYER6\n";
        return 32;
    }
    if (contains(shots, "HISTORY")) {
        std::cerr << "FAIL shot mirror leaked non-shot stage HISTORY\n";
        return 10;
    }
    if (!h.shot_written || h.shot_failed) {
        std::cerr << "FAIL shot health written=" << h.shot_written
                  << " failed=" << h.shot_failed << "\n";
        return 11;
    }
    if (!h.shot_bytes) {
        std::cerr << "FAIL shot_bytes not tracked\n";
        return 12;
    }

    // --- rotation shape: .1 .. .5 exist, .6 never appears ------------------
    int rotated = 0;
    for (int round = 0; round < 40 && rotated < 12; ++round) {
        for (int i = 0; i < 400; ++i) diagnostic("HISTORY", false, "filler=%d", i);
        diagnostic("FIRE", true, "id=%d synthetic=1", round + 100);
        diagnostic_flush();
        rotated = int(diagnostic_health().rotations);
    }
    if (rotated < 3) {
        std::cerr << "FAIL only " << rotated << " rotations; expected the log to roll\n";
        return 13;
    }
    if (!fs::exists("diagnostic-fixture.log.1")) {
        std::cerr << "FAIL no .1 segment after rotation\n";
        return 14;
    }
    if (!fs::exists("diagnostic-fixture.log.5")) {
        std::cerr << "FAIL no .5 segment; retention is not 6 deep\n";
        return 15;
    }
    if (fs::exists("diagnostic-fixture.log.6")) {
        std::cerr << "FAIL .6 exists; retention exceeded 6\n";
        return 16;
    }
    // The legacy single-rename name must be gone so nobody reads a stale copy.
    if (fs::exists("diagnostic-fixture.log.previous")) {
        std::cerr << "FAIL legacy .previous segment present\n";
        return 17;
    }
    std::ifstream active("diagnostic-fixture.log");
    const std::string activeText((std::istreambuf_iterator<char>(active)), {});
    if (!contains(activeText, "HEALTH") || !contains(activeText, "session=")) {
        std::cerr << "FAIL active log has no HEALTH/session envelope\n";
        return 18;
    }
    if (!contains(activeText, "pending=") || !contains(activeText, "segments=")) {
        std::cerr << "FAIL HEALTH footer lacks pending/segments\n";
        return 19;
    }

    // --- failed-write path is reported, not thrown -------------------------
    // A path *under a regular file* fails with ENOTDIR on both Linux and Wine.
    // (A missing directory does not: Wine creates it, so it cannot test this.)
    diagnostic_stop();
    {
        std::FILE* blocker = std::fopen("diagnostic-blocker.txt", "wb");
        if (!blocker || std::fputs("not a directory", blocker) < 0 || std::fclose(blocker) != 0) {
            std::cerr << "FAIL could not create the unwritable-path blocker\n";
            return 25;
        }
    }
    diagnostic_start("diagnostic-blocker.txt/log", 4096, 2);
    diagnostic("FIRE", true, "id=2 synthetic=1");
    diagnostic_flush();
    if (!diagnostic_health().failed) {
        std::cerr << "FAIL unwritable path did not report failure\n";
        return 3;
    }
    diagnostic_stop();

    // --- concurrency: no loss at uncontended capacity ----------------------
    diagnostic_start("diagnostic-concurrency.log", 8L * 1024 * 1024, 3);
    const auto before = diagnostic_health();
    std::array<std::thread, 4> producers;
    for (auto& p : producers)
        p = std::thread([] {
            for (int i = 0; i < 80; ++i) diagnostic("CONCURRENT", false, "i=%d", i);
        });
    for (auto& p : producers) p.join();
    diagnostic_flush();
    const auto after = diagnostic_health();
    diagnostic_stop();
    if (after.dropped != before.dropped || after.written - before.written != 320) {
        std::cerr << "FAIL concurrent capture loses uncontended-capacity events\n";
        return 4;
    }
    const std::string concurrent = readAll("diagnostic-concurrency.log");
    if (!contains(concurrent, "CONCURRENT")) {
        std::cerr << "FAIL concurrent capture wrote nothing\n";
        return 20;
    }

    // --- genuine overflow still reports overwrites, not drops --------------
    // 6000 lines with no trigger keeps the writer asleep (250 ms poll) while
    // the ring holds 4096, so the oldest queued lines must be evicted and
    // counted rather than silently dropped.
    diagnostic_start("diagnostic-overflow.log", 1L * 1024 * 1024, 2);
    const auto overflowBefore = diagnostic_health();
    for (int i = 0; i < 6000; ++i) diagnostic("FLOOD", false, "i=%d", i);
    diagnostic_flush();
    const auto overflow = diagnostic_health();
    diagnostic_stop();
    if (!overflow.overwritten) {
        std::cerr << "FAIL 6000-line flood did not report overwrites\n";
        return 22;
    }
    if (overflow.dropped != overflowBefore.dropped) {
        std::cerr << "FAIL flood dropped lines instead of evicting them\n";
        return 23;
    }
    if (overflow.written <= overflowBefore.written) {
        std::cerr << "FAIL flood wrote nothing\n";
        return 24;
    }

    // --- bulk filter: per-tick plumbing dropped, analysis + shot stages kept ---
    {
        diagnostic_start("diagnostic-filter.log", 1L * 1024 * 1024, 2);
        diagnostic_set_bulk_filter(true);
        for (int i = 0; i < 50; ++i) {
            diagnostic("HISTORY", false, "bulk=1 i=%d", i);
            diagnostic("ATTACK_REQUEST", false, "bulk=1 i=%d", i);
        }
        diagnostic("HORIZON", false, "analysis=1");
        diagnostic("FIRE", true, "id=7 synthetic=1");
        diagnostic_flush();
        const auto filtered = diagnostic_health();
        diagnostic_set_bulk_filter(false);
        diagnostic_stop();
        const auto text = readAll("diagnostic-filter.log");
        if (contains(text, "bulk=1")) {
            std::cerr << "FAIL bulk stages survived the filter\n";
            return 30;
        }
        if (!contains(text, "HORIZON") || !contains(text, "FIRE")) {
            std::cerr << "FAIL filter dropped an analysis or shot stage\n";
            return 31;
        }
        if (filtered.dropped != 0) {
            std::cerr << "FAIL filtered stages were counted as dropped evidence\n";
            return 32;
        }
        if (!diagnostic_stage_is_bulk("LAYER6") || diagnostic_stage_is_bulk("SHOT_LAYER6")) {
            std::cerr << "FAIL bulk classification confuses LAYER6 with SHOT_LAYER6\n";
            return 33;
        }
    }

    // --- a fresh start must not truncate existing segments -----------------
    diagnostic_start("diagnostic-fixture.log", 4096, 6);
    diagnostic("FIRE", true, "id=999 synthetic=1");
    diagnostic_flush();
    diagnostic_stop();
    if (!fs::exists("diagnostic-fixture.log.1")) {
        std::cerr << "FAIL restart destroyed the .1 segment\n";
        return 21;
    }

    if (diagnostic_active()) {
        std::cerr << "FAIL diagnostics still active after shutdown\n";
        return 36;
    }
    std::cout << "multi-segment retention, shot mirror, async flush, overwrite and "
                 "failed-write health PASS (rotations="
              << rotated << ", segments=" << h.segments << ")\n";
    return 0;
}
#else
int main() { std::cerr << "FAIL bounded production diagnostics transport missing\n"; return 1; }
#endif
