#include "patriciasd/miner.hpp"
#include <algorithm>
#include <limits>
#include <ostream>
#include <utility>

namespace patriciasd {
namespace {
Count added(Count a, Count b) {
    if (b > std::numeric_limits<Count>::max() - a) throw std::overflow_error("Mining counter overflow");
    return a + b;
}
void validate_candidate(std::span<const ItemId> description, Counts support) {
    support.validate();
    if (description.empty() || support.total == 0) throw std::invalid_argument("Expected nonempty supported candidate");
}
void record(std::vector<Count>& by_length, Count& total, std::size_t length) {
    if (by_length.size() <= length) by_length.resize(length + 1);
    const auto next_length = added(by_length[length], 1);
    const auto next_total = added(total, 1);
    by_length[length] = next_length; total = next_total;
}
void merge_batch(std::vector<Count>& by_length, Count& total, std::size_t prefix_length,
                 std::span<const Count> extensions) {
    if (extensions.size() < 2 || extensions[0] != 0) throw std::invalid_argument("Expected strict extension histogram");
    if (prefix_length > std::numeric_limits<std::size_t>::max() - extensions.size()) throw std::overflow_error("Histogram size overflow");
    Count increment = 0;
    for (const auto count : extensions) increment = added(increment, count);
    const auto new_total = added(total, increment);
    auto updated = by_length; // preflight: do not partially mutate a count-only batch
    updated.resize(std::max(updated.size(), prefix_length + extensions.size()));
    for (std::size_t q = 1; q < extensions.size(); ++q)
        updated[prefix_length + q] = added(updated[prefix_length + q], extensions[q]);
    by_length.swap(updated); total = new_total;
}
} // namespace

bool CandidateSink::try_accept_batch(std::span<const ItemId>, Counts, std::span<const Count>) { return false; }
void CountOnlySink::accept(std::span<const ItemId> description, Counts support) {
    validate_candidate(description, support);
    record(by_length_, total_, description.size());
}
bool CountOnlySink::try_accept_batch(std::span<const ItemId> prefix, Counts support,
                                    std::span<const Count> extension_counts) {
    support.validate();
    if (support.total == 0) throw std::invalid_argument("Unsupported direct batch");
    merge_batch(by_length_, total_, prefix.size(), extension_counts);
    return true;
}
void FimiWriter::accept(std::span<const ItemId> description, Counts support) {
    validate_candidate(description, support);
    std::vector<ItemId> canonical(description.begin(), description.end());
    std::sort(canonical.begin(), canonical.end());
    if (std::adjacent_find(canonical.begin(), canonical.end()) != canonical.end()) throw std::invalid_argument("Duplicate candidate item");
    for (const auto item : canonical) output_ << item << ' ';
    output_ << '(' << support.total << ")\n";
    if (!output_) throw std::runtime_error("Error writing frequent itemsets");
}
void write_length_counts(std::ostream& output, std::span<const Count> histogram) {
    output << "length count\n";
    for (std::size_t length = 1; length < histogram.size(); ++length)
        if (histogram[length]) output << length << ' ' << histogram[length] << '\n';
    if (!output) throw std::runtime_error("Error writing length counts");
}

MiningStats DfsMiner::run(ConditionalView root, Count min_support, CandidateSink& sink, const DescriptionPolicy* policy) const {
    if (min_support == 0) throw std::invalid_argument("min_support must be positive");
    MiningStats stats;
    if ((policy && policy->max_depth() == 0) || root.coverage().total < min_support) return stats;
    ConditionalCounter counter;
    CountingScratch scratch;
    DirectEnumerator direct;
    const auto count = [&](const ConditionalView& view) {
        auto result = counter.count(view, scratch);
        stats.conditional_calls = added(stats.conditional_calls, 1);
        stats.node_full_scans = added(stats.node_full_scans, static_cast<Count>(result.stats().node_full_scans));
        stats.positions_scanned = added(stats.positions_scanned, static_cast<Count>(result.stats().positions_scanned));
        return result;
    };
    std::vector<SearchFrame> stack;
    stack.push_back({count(root), 0, {}});
    stats.frames_created = 1; stats.max_stack_size = 1;

    while (!stack.empty()) {
        auto& frame = stack.back();
        const auto entries = frame.counted.items().entries();
        if (frame.next_candidate == entries.size()) { stack.pop_back(); continue; }
        // Advance this cursor BEFORE entering the child; never change parent IL/prefix.
        const auto& entry = entries[frame.next_candidate++];
        stats.candidate_checks = added(stats.candidate_checks, 1);
        if (entry.support.total < min_support || (policy && !policy->allows(frame.prefix, entry.external_id))) continue;

        const auto rank = entry.rank;
        const auto support = entry.support;
        auto description = frame.prefix; // own child path, no move out of parent
        description.push_back(entry.external_id);
        sink.accept(description, support);
        record(stats.by_length, stats.emitted, description.size());
        if (rank == 0 || (policy && description.size() == policy->max_depth())) continue; // no earlier ranks exist; not a DirectEnumerator

        // Only the existing counter creates extension supports. No Dataset is available here.
        const auto child_view = frame.counted.condition_on(rank);
        auto child = count(child_view);
        if (direct_ == DirectMode::On) {
            if (const auto batch = direct.detect(child, min_support, policy == nullptr)) {
                // Preflight the complete statistics before emitting or accepting a bulk batch.
                struct Forward final : CandidateSink {
                    CandidateSink& sink; MiningStats& stats;
                    Forward(CandidateSink& s, MiningStats& t):sink(s),stats(t){}
                    void accept(std::span<const ItemId> p, Counts c) override { sink.accept(p,c); record(stats.by_length,stats.emitted,p.size()); }
                } forward(sink, stats);
                if (!policy) merge_batch(stats.by_length, stats.emitted, description.size(), batch->by_added_length());
                const auto emitted = direct.emit(description, *batch, policy ? static_cast<CandidateSink&>(forward) : sink, policy);
                stats.direct_batches = added(stats.direct_batches, 1);
                stats.direct_generated = added(stats.direct_generated, emitted.generated);
                if (emitted.bulk_counted) stats.bulk_direct_batches = added(stats.bulk_direct_batches, 1);
                continue; // parent cursor already points to the next sibling
            }
        }
        auto projection_depth = frame.projection_depth;
        std::size_t frequent = 0;
        for (const auto& e : child.items().entries()) if (e.support.total >= min_support && (!policy || policy->allows(description,e.external_id))) ++frequent;
        if (frequent > 1 && (projection_ == ProjectionPolicy::Always ||
            (projection_ == ProjectionPolicy::Heuristic && description.size() < 3 && frequent > 10))) {
            auto projected = ProjectionBuilder{}.materialize(child, min_support, policy, description);
            stats.physical_projections = added(stats.physical_projections, 1);
            stats.projection_nodes = added(stats.projection_nodes, projected.stats.nodes);
            stats.projection_segment_items = added(stats.projection_segment_items, projected.stats.segment_items);
            stats.projection_endpoints = added(stats.projection_endpoints, projected.stats.endpoints);
            stats.projection_build_nanoseconds = added(stats.projection_build_nanoseconds, projected.stats.build_nanoseconds);
            child = count(projected.view);
            ++projection_depth;
            stats.max_projection_depth = std::max(stats.max_projection_depth, projection_depth);
        }
        stack.push_back({std::move(child), 0, std::move(description), projection_depth});
        // No reference/span into the old stack is used after push_back may reallocate it.
        stats.frames_created = added(stats.frames_created, 1);
        stats.max_stack_size = std::max(stats.max_stack_size, stack.size());
    }
    return stats;
}
} // namespace patriciasd
