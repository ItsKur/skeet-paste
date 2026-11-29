#pragma once
#include <cstdint>
namespace skeet::rage {
// Counters are transport health, never gameplay success rates.
struct DiagnosticHealth {
    std::uint64_t written=0, failed=0, dropped=0, overwritten=0, rotations=0;
    std::uint64_t pending=0;      // queued lines not yet on disk
    std::uint64_t segments=0;     // segments retained per file (active + rotated)
    std::uint64_t bytes=0;        // bytes accepted into the main log
    std::uint64_t shot_written=0, shot_failed=0, shot_rotations=0, shot_bytes=0;
};
struct DiagnosticContext {
    int previous_command, previous_target;
    DiagnosticContext(int command, int target) noexcept;
    ~DiagnosticContext();
};
// Producers never wait for disk or the queue lock. All arguments are snapshots.
// limit<=0 falls back to the built-in 8 MiB; segments<1 falls back to 6.
void diagnostic_start(const char* path="skeet-resolver.log", long limit=8L*1024*1024, int segments=6) noexcept;
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf,3,4)))
#endif
void diagnostic(const char* stage, bool trigger, const char* format, ...) noexcept;
DiagnosticHealth diagnostic_health() noexcept;
bool diagnostic_active() noexcept;
// Per-tick plumbing stages (about 90% of the bytes in a real session, none of
// which feed shot analysis) are dropped at the producer while this is on. Off
// by default so the transport itself stays unfiltered; the client enables it
// at startup unless SKEET_DIAG_VERBOSE is set. Shot-path stages are never dropped.
void diagnostic_set_bulk_filter(bool enabled) noexcept;
bool diagnostic_stage_is_bulk(const char* stage) noexcept;
// Blocking drain is for fixtures/shutdown only, NEVER command processing.
void diagnostic_flush() noexcept;
void diagnostic_stop() noexcept;
}