#pragma once
#include "conditional.hpp"
#include "description_policy.hpp"
namespace patriciasd {
enum class ProjectionPolicy { Never, Heuristic, Always };
struct ProjectionStats {
    std::size_t nodes = 0, segment_items = 0, endpoints = 0;
    std::uint64_t build_nanoseconds = 0;
};
struct ProjectionResult { ConditionalView view; ProjectionStats stats; };
class ProjectionBuilder final {
public:
    ProjectionResult materialize(const CountedView& source, Count min_support, const DescriptionPolicy* policy = nullptr,
                                 std::span<const ItemId> prefix = {}) const;
};
}
