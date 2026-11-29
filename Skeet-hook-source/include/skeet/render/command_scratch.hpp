#pragma once
#include <cstring>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace skeet::ui {
// Own aligned, typed storage rather than aliasing objects into the byte stream.
// Keep the high-water size so repeated commands neither allocate nor initialize
// elements that will immediately be overwritten by the payload copy.
template <class T> class CommandScratch {
    static_assert(std::is_trivially_copyable_v<T>);
    std::vector<T> storage_;

public:
    std::span<const T> copy(std::span<const std::byte> payload, std::size_t count) {
        if (count > payload.size() / sizeof(T))
            throw std::invalid_argument("Truncated render payload");
        if (storage_.size() < count)
            storage_.resize(count);
        if (count)
            std::memcpy(storage_.data(), payload.data(), count * sizeof(T));
        return {storage_.data(), count};
    }
};
} // namespace skeet::ui
