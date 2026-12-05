#include "patriciasd/direct_enumerator.hpp"
#include "patriciasd/miner.hpp"
#include <limits>
#include <utility>

namespace patriciasd {
namespace {
Count add(Count a, Count b) {
    if (b > std::numeric_limits<Count>::max() - a) throw std::overflow_error("Direct/binomial counter overflow");
    return a + b;
}
} // namespace

std::vector<Count> checked_binomial_row(std::size_t n) {
    // C(68,34) already exceeds uint64. Avoid large or overflowing allocations.
    if (n > 67) throw std::overflow_error("Binomial coefficient exceeds uint64");
    std::vector<Count> row(n + 1);
    row[0] = 1;
    for (std::size_t i = 1; i <= n; ++i)
        for (std::size_t k = i; k > 0; --k) row[k] = add(row[k], row[k - 1]);
    return row;
}
EqualCoverBatch::EqualCoverBatch(ConditionalView source, std::vector<ItemId> items,
    std::vector<Count> by_added_length, Count generated)
    : source_(std::move(source)), items_(std::move(items)),
      by_added_length_(std::move(by_added_length)), generated_(generated) {}

std::optional<EqualCoverBatch> DirectEnumerator::detect(const CountedView& current, Count minimum, bool plan_counts) const {
    if (minimum == 0) throw std::invalid_argument("min_support must be positive");
    const auto coverage = current.view().coverage();
    std::vector<ItemId> items;
    for (const auto& entry : current.items().entries()) {
        if (entry.support.total < minimum) continue;
        if (entry.support.total != coverage.total) return std::nullopt;
        if (entry.support.positive != coverage.positive)
            throw std::logic_error("Equal nested coverage must have equal positive support");
        items.push_back(entry.external_id);
    }
    if (items.empty()) return std::nullopt;
    if (!plan_counts) return EqualCoverBatch(current.view(), std::move(items), {0}, 0);
    auto row = checked_binomial_row(items.size());
    row[0] = 0;
    Count generated = 0;
    for (const auto count : row) generated = add(generated, count);
    return EqualCoverBatch(current.view(), std::move(items), std::move(row), generated);
}

DirectEmission DirectEnumerator::emit(std::span<const ItemId> prefix, const EqualCoverBatch& batch,
                                     CandidateSink& sink, const DescriptionPolicy* policy) const {
    // Check the canonical path without attempting to infer arbitrary external TIDs.
    std::optional<Rank> previous;
    const auto& order = batch.source_.trie().order();
    for (const auto item : prefix) {
        if (!order.contains(item)) continue; // ancestor outside the projected item universe
        const auto rank = order.rank(item);
        if (rank < batch.source_.rank_limit() || (previous && rank >= *previous))
            throw std::invalid_argument("Direct prefix is not a canonical ancestor path");
        previous = rank;
    }
    if (!policy && batch.by_added_length().size() < 2) throw std::invalid_argument("Unplanned direct batch requires a description policy");
    if (!policy && sink.try_accept_batch(prefix, batch.support(), batch.by_added_length()))
        return {batch.generated(), true};

    struct Frame { std::size_t next; std::size_t limit; };
    std::vector<Frame> stack{{0, batch.items_.size()}};
    std::vector<ItemId> description(prefix.begin(), prefix.end());
    Count emitted = 0;
    while (!stack.empty()) {
        auto& frame = stack.back();
        if (frame.next == frame.limit) {
            stack.pop_back();
            if (!stack.empty()) description.pop_back();
            continue;
        }
        const auto index = frame.next++;
        if (policy && !policy->allows(description, batch.items_[index])) continue;
        description.push_back(batch.items_[index]);
        sink.accept(description, batch.support());
        emitted = add(emitted, 1);
        if (index && (!policy || description.size() < policy->max_depth())) stack.push_back({0, index});
        else description.pop_back();
    }
    if (!policy && emitted != batch.generated()) throw std::logic_error("Direct enumeration count mismatch");
    return {emitted, false};
}
} // namespace patriciasd
