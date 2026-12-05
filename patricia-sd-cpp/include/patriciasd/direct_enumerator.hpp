#pragma once
#include "conditional.hpp"
#include "description_policy.hpp"

namespace patriciasd {
class CandidateSink;

// Exact row C(n,0)..C(n,n), with no overflowing multiply-before-divide step.
std::vector<Count> checked_binomial_row(std::size_t n);

class EqualCoverBatch final {
public:
    Counts support() const noexcept { return source_.coverage(); }
    std::span<const ItemId> items() const noexcept { return items_; } // ascending rank
    std::span<const Count> by_added_length() const noexcept { return by_added_length_; }
    Count generated() const noexcept { return generated_; } // strict, nonempty extensions
private:
    friend class DirectEnumerator;
    EqualCoverBatch(ConditionalView source, std::vector<ItemId> items,
                    std::vector<Count> by_added_length, Count generated);
    ConditionalView source_; // owns tree lifetime, only immutable state
    std::vector<ItemId> items_;
    std::vector<Count> by_added_length_; // index 0 is zero (not C(n,0))
    Count generated_;
};

struct DirectEmission { Count generated; bool bulk_counted; };

class DirectEnumerator final {
public:
    // Only a counted, nested conditional base can establish equal coverage.
    // Infrequent entries are ignored. Empty continuation sets return nullopt.
    std::optional<EqualCoverBatch> detect(const CountedView& current, Count min_support, bool plan_counts = true) const;
    // prefix must be the description for batch's conditional base; no Counter calls.
    DirectEmission emit(std::span<const ItemId> prefix, const EqualCoverBatch& batch,
                        CandidateSink& sink, const DescriptionPolicy* policy = nullptr) const;
};
} // namespace patriciasd
