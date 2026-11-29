#pragma once
// Ragebot peek-latency instrumentation. Compiled out unless the build defines
// SKEET_RAGE_PROFILE (cmake -DSKEET_RAGE_PROFILE=ON). It never changes behavior:
// it only reads the clock and appends text to skeet_rage_peek_profile.log in the
// game's working directory.
//
// Two questions it answers:
//   1. CPU: how many cycles per command does each scan stage cost?
//   2. Gates: between the first tick a point had damage and the tick the shot was
//      recorded, which gate held the shot back on each tick?
#include <cstdint>

namespace skeet::rage::profile {

enum class Stage : unsigned {
    process_command,   // whole process_rage_command (wall clock on the command thread)
    scan_candidate,    // one record scan (may run on a job thread; CPU time)
    scan_hitboxes,     // prepare_rage_scan_hitboxes for the primary + alternative poses
    scan_hypotheses,   // build_optional_scan_hypotheses
    scan_descriptors,  // descriptors(): multipoint and safe-point generation
    scan_project,      // project() summed over points
    scan_trace,        // damage_ray / trace_ballistic_bullet summed over points
    scan_hitchance,    // per-point hitchance inside the scan
    scan_refine,       // refine() of the selected points
    final_hitchance,   // evaluate_target_hitchance in the commit stage
    count_
};

struct TickInfo {
    std::int32_t command_number;
    bool acquired;          // single-target selection found a target (always true for multi)
    unsigned batch_count;   // candidates that completed the scan with damage > 0
    unsigned status;        // static_cast<unsigned>(TargetFiringStatus)
    bool have_choice;       // select_target_for_shot returned a candidate
    std::uint32_t entity;
    std::int32_t damage;
    std::int32_t minimum_damage;
    float chance;           // chance written by the scan / final selection (0..1)
    float minimum_chance;   // required chance (0..1)
};

} // namespace skeet::rage::profile

#if defined(SKEET_RAGE_PROFILE)
#include <atomic>
#include <x86intrin.h>

namespace skeet::rage::profile {

struct Counters {
    std::atomic<std::uint64_t> cycles[static_cast<unsigned>(Stage::count_)];
    std::atomic<std::uint64_t> calls[static_cast<unsigned>(Stage::count_)];
};
Counters& counters() noexcept;

class Scope {
public:
    explicit Scope(Stage stage) noexcept : stage_(stage), start_(__rdtsc()) {}
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    ~Scope() {
        const auto end = __rdtsc();
        auto& c = counters();
        c.cycles[static_cast<unsigned>(stage_)].fetch_add(end - start_, std::memory_order_relaxed);
        c.calls[static_cast<unsigned>(stage_)].fetch_add(1, std::memory_order_relaxed);
    }

private:
    Stage stage_;
    std::uint64_t start_;
};

// Call once per process_rage_command, on the command thread, after the final
// firing status is known. Emits peek traces and periodic stage summaries.
void note_tick(const TickInfo& info);

} // namespace skeet::rage::profile

#define SKEET_PROFILE_CAT2(a, b) a##b
#define SKEET_PROFILE_CAT(a, b) SKEET_PROFILE_CAT2(a, b)
#define SKEET_PROFILE_SCOPE(stage)                                                           \
    ::skeet::rage::profile::Scope SKEET_PROFILE_CAT(skeet_profile_scope_, __LINE__)(         \
        ::skeet::rage::profile::Stage::stage)
#define SKEET_PROFILE_NOTE_TICK(info) ::skeet::rage::profile::note_tick(info)
#else
#define SKEET_PROFILE_SCOPE(stage) static_cast<void>(0)
#define SKEET_PROFILE_NOTE_TICK(info) static_cast<void>(0)
#endif
