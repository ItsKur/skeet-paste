#include "skeet/render/command_scratch.hpp"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>

using skeet::ui::CommandScratch;

namespace {
std::size_t allocations = 0;
bool count_allocations = false;
}
void* operator new(std::size_t bytes) {
    if (auto* result = std::malloc(bytes ? bytes : 1)) {
        if (count_allocations)
            ++allocations;
        return result;
    }
    throw std::bad_alloc();
}
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }

int main() {
    CommandScratch<char16_t> text;
    assert(text.copy({}, 0).empty());
    const std::array<char16_t, 6> original{u'A', u'\0', u'\n', u'\a', 0xd83d, 0xde00};
    // Text payloads need not have the alignment required by the destination.
    std::array<std::byte, sizeof(original) + 1> unaligned{};
    std::memcpy(unaligned.data() + 1, original.data(), sizeof(original));
    const auto bytes = std::span<const std::byte>(unaligned).subspan(1);
    auto decoded = text.copy(bytes, original.size());
    const auto* allocation = decoded.data();
    assert(std::memcmp(decoded.data(), original.data(), sizeof(original)) == 0);
    for (int frame = 0; frame < 10000; ++frame) {
        decoded = text.copy(bytes, 2);
        assert(decoded.size() == 2 && decoded.data() == allocation);
        assert(decoded[0] == u'A' && decoded[1] == 0);
        assert(text.copy({}, 0).empty());
        decoded = text.copy(bytes, original.size());
        assert(decoded.data() == allocation);
    }
    bool rejected = false;
    try { text.copy(bytes, std::numeric_limits<std::size_t>::max()); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    assert(text.copy(bytes, original.size()).data() == allocation);

    struct Vertex { float x, y; std::uint32_t color; };
    const std::array<Vertex, 2> vertices{{{1.5f, -3.f, 0xff123456}, {0.f, 10.f, 0}}};
    CommandScratch<Vertex> geometry;
    const auto copied = geometry.copy(std::as_bytes(std::span(vertices)), vertices.size());
    assert(copied.size() == vertices.size());
    assert(std::memcmp(copied.data(), vertices.data(), sizeof(vertices)) == 0);
    assert(reinterpret_cast<std::uintptr_t>(copied.data()) % alignof(Vertex) == 0);
    rejected = false;
    try { geometry.copy(std::as_bytes(std::span(vertices)).first(sizeof(Vertex) - 1), 1); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    // Measure actual heap calls for repeated HUD labels and geometry after
    // warm-up, including shorter commands between full-sized commands.
    std::array<char16_t, 120> label{};
    std::array<Vertex, 256> batch{};
    text.copy(std::as_bytes(std::span(label)), label.size());
    geometry.copy(std::as_bytes(std::span(batch)), batch.size());
    count_allocations = true;
    for (int frame = 0; frame < 10000; ++frame) {
        text.copy(std::as_bytes(std::span(label)), label.size());
        text.copy(std::as_bytes(std::span(label)), 5);
        geometry.copy(std::as_bytes(std::span(batch)), batch.size());
        geometry.copy(std::as_bytes(std::span(batch)), 3);
    }
    count_allocations = false;
    std::printf("Repeated render payloads: %zu heap allocations in 10000 frames\n", allocations);
    assert(allocations == 0);
}
