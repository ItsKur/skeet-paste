#pragma once
#include "policy.hpp"
#include <filesystem>

namespace skeet::resolver_runtime {
// Start/stop are lifecycle calls; command and feedback paths only try-lock memory.
void database_start(const std::filesystem::path&) noexcept;
void database_stop() noexcept;
bool database_load(std::uint64_t identity, PlayerMemory&) noexcept;
void database_save(const PlayerMemory&) noexcept;
struct DatabaseHealth { std::uint64_t loaded = 0, saved = 0, dropped = 0, failed = 0; };
DatabaseHealth database_health() noexcept;
} // namespace skeet::resolver_runtime
