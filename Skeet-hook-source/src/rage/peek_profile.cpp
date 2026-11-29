#include "skeet/rage/peek_profile.hpp"

#if defined(SKEET_RAGE_PROFILE)
#include <array>
#include <cstdio>
#include <windows.h>

namespace skeet::rage::profile {
namespace {
constexpr unsigned stage_count = static_cast<unsigned>(Stage::count_);
constexpr std::array<const char*, stage_count> stage_names{
    "process_command", "scan_candidate", "scan_hitboxes", "scan_hypotheses", "scan_descriptors",
    "scan_project",    "scan_trace",     "scan_hitchance", "scan_refine",    "final_hitchance"};
// Indexed by TargetFiringStatus. Each name says which gate held the shot.
constexpr std::array<const char*, 7> status_names{
    "no_point",            // empty_batch: nothing completed the scan with damage
    "final_reject",        // rejected_batch: a point existed but final hitchance/damage said no
    "delay_or_retained",   // retained_target: delay_shot / timing retained the target
    "not_ready",           // readiness_stopped: weapon/timing not ready
    "post_angles_stopped", // post_angles_stopped
    "attack_only",         // attack_button_only
    "FIRED"};              // recorded
constexpr unsigned recorded_status = 6;
constexpr unsigned idle_ticks_before_lost = 4;
constexpr std::uint32_t summary_period_ticks = 256;

std::FILE* sink() noexcept {
    static std::FILE* file = [] {
        auto* f = std::fopen("skeet_rage_peek_profile.log", "ab");
        if (f)
            std::fprintf(f,
                         "# stage cycles are summed over threads except process_command, which is "
                         "command-thread wall time. us = cycles / cycles_per_us.\n");
        return f;
    }();
    return file;
}

struct Clock {
    std::uint64_t tsc0 = __rdtsc();
    LARGE_INTEGER qpc0 = [] {
        LARGE_INTEGER v;
        QueryPerformanceCounter(&v);
        return v;
    }();
    LARGE_INTEGER frequency = [] {
        LARGE_INTEGER v;
        QueryPerformanceFrequency(&v);
        return v;
    }();
    double cycles_per_us() const noexcept {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        const double us = double(now.QuadPart - qpc0.QuadPart) * 1e6 / double(frequency.QuadPart);
        return us > 1000.0 ? double(__rdtsc() - tsc0) / us : 0.0;
    }
};

struct PeekTrace {
    bool active = false;
    std::int32_t first_command = 0;
    std::int32_t last_command = 0;
    unsigned ticks = 0;
    unsigned idle = 0;
    std::array<unsigned, status_names.size()> status{};
    // Worst blocking tick so far, so one line says by how much hitchance fell short.
    float worst_chance_gap = 0.0f;
    float chance_at_worst = 0.0f;
    float required_at_worst = 0.0f;
    std::int32_t damage_at_first = 0;
    std::int32_t minimum_damage_at_first = 0;
};

void write_trace(std::FILE* f, const char* verdict, const PeekTrace& trace) {
    std::fprintf(f, "PEEK %s first_cmd=%d end_cmd=%d ticks=%u dmg_first=%d/min%d", verdict,
                 trace.first_command, trace.last_command, trace.ticks, trace.damage_at_first,
                 trace.minimum_damage_at_first);
    for (unsigned i = 0; i < trace.status.size(); ++i)
        if (trace.status[i])
            std::fprintf(f, " %s=%u", status_names[i], trace.status[i]);
    if (trace.worst_chance_gap > 0.0f)
        std::fprintf(f, " worst_hc=%.1f%%/need%.1f%%", trace.chance_at_worst * 100.0f,
                     trace.required_at_worst * 100.0f);
    std::fputc('\n', f);
}

Clock& clock_instance() noexcept {
    static Clock clock;
    return clock;
}

void write_summary(std::FILE* f, std::uint32_t ticks) {
    const double per_us = clock_instance().cycles_per_us();
    auto& c = counters();
    std::fprintf(f, "STAGES ticks=%u cycles_per_us=%.0f", ticks, per_us);
    for (unsigned i = 0; i < stage_count; ++i) {
        const auto cycles = c.cycles[i].exchange(0, std::memory_order_relaxed);
        const auto calls = c.calls[i].exchange(0, std::memory_order_relaxed);
        if (!calls)
            continue;
        const double per_call = double(cycles) / double(calls);
        std::fprintf(f, " | %s calls=%llu avg=%.0fcy", stage_names[i],
                     static_cast<unsigned long long>(calls), per_call);
        if (per_us > 0.0)
            std::fprintf(f, "(%.1fus) total/tick=%.1fus", per_call / per_us,
                         double(cycles) / double(ticks) / per_us);
    }
    std::fputc('\n', f);
}
} // namespace

Counters& counters() noexcept {
    static Counters instance{};
    return instance;
}

void note_tick(const TickInfo& info) {
    static PeekTrace trace;
    static std::uint32_t ticks_since_summary = 0;
    auto* f = sink();
    if (!f)
        return;
    clock_instance(); // start calibrating on the first tick, not the first summary
    const unsigned status = info.status < status_names.size() ? info.status : 0U;
    if (info.batch_count) {
        if (!trace.active) {
            trace = {};
            trace.active = true;
            trace.first_command = info.command_number;
            trace.damage_at_first = info.damage;
            trace.minimum_damage_at_first = info.minimum_damage;
        }
        trace.idle = 0;
        ++trace.ticks;
        trace.last_command = info.command_number;
        ++trace.status[status];
        const float gap = info.minimum_chance - info.chance;
        if (status != recorded_status && gap > trace.worst_chance_gap) {
            trace.worst_chance_gap = gap;
            trace.chance_at_worst = info.chance;
            trace.required_at_worst = info.minimum_chance;
        }
        if (status == recorded_status) {
            write_trace(f, "FIRED", trace);
            std::fflush(f);
            trace = {};
        }
    } else if (trace.active && ++trace.idle >= idle_ticks_before_lost) {
        write_trace(f, "LOST", trace);
        std::fflush(f);
        trace = {};
    }
    if (++ticks_since_summary >= summary_period_ticks) {
        write_summary(f, ticks_since_summary);
        ticks_since_summary = 0;
        std::fflush(f);
    }
}
} // namespace skeet::rage::profile
#endif
