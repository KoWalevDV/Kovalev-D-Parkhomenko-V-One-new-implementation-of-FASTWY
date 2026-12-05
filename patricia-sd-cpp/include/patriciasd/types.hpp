#pragma once
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace patriciasd {
using ItemId = std::uint32_t;
using FeatureId = std::uint32_t;
using Rank = std::uint32_t;
using NodeId = std::uint32_t;
using Count = std::uint64_t;
inline constexpr NodeId invalid_node = std::numeric_limits<NodeId>::max();

struct Counts {
    Count total = 0;
    Count positive = 0;
    void validate() const {
        if (positive > total) throw std::invalid_argument("positive count exceeds total");
    }
    Counts& operator+=(Counts other) {
        validate(); other.validate();
        constexpr auto maximum = std::numeric_limits<Count>::max();
        if (other.total > maximum - total || other.positive > maximum - positive)
            throw std::overflow_error("Counts overflow");
        total += other.total;
        positive += other.positive;
        return *this;
    }
    friend Counts operator+(Counts left, Counts right) { return left += right; }
    bool operator==(const Counts&) const = default;
};
using Population = Counts;

struct OccurrenceRef {
    NodeId node;
    std::uint32_t offset;
    bool operator==(const OccurrenceRef&) const = default;
};
} // namespace patriciasd
