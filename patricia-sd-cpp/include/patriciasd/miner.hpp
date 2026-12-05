#pragma once
#include "direct_enumerator.hpp"
#include "projection.hpp"
#include <iosfwd>

namespace patriciasd {
class CandidateSink {
public:
    virtual ~CandidateSink() = default;
    // The description is the current external-ID path (decreasing ranks within each local order).
    // This span is valid during the callback only. Copy it to retain a result.
    virtual void accept(std::span<const ItemId> description, Counts support) = 0;
    // Default false: enumerate every extension via accept. Only count-only opts in.
    // extension_counts[q] counts strict extensions with q new items; [0] must be 0.
    virtual bool try_accept_batch(std::span<const ItemId> prefix, Counts support,
                                  std::span<const Count> extension_counts);
};

class CountOnlySink final : public CandidateSink {
public:
    void accept(std::span<const ItemId> description, Counts support) override;
    bool try_accept_batch(std::span<const ItemId> prefix, Counts support,
                          std::span<const Count> extension_counts) override;
    std::span<const Count> by_length() const noexcept { return by_length_; }
    Count total() const noexcept { return total_; }
private:
    std::vector<Count> by_length_{0}; // index 0 remains zero: no empty itemset
    Count total_ = 0;
};

class FimiWriter final : public CandidateSink {
public:
    explicit FimiWriter(std::ostream& output) : output_(output) {}
    void accept(std::span<const ItemId> description, Counts support) override;
private:
    std::ostream& output_;
};

struct SearchFrame {
    CountedView counted; // immutable view + its own immutable ItemList
    std::size_t next_candidate = 0;
    std::vector<ItemId> prefix;
    std::size_t projection_depth = 0;
};

struct MiningStats {
    Count emitted = 0;
    std::vector<Count> by_length{0};
    Count candidate_checks = 0;
    Count conditional_calls = 0;
    Count node_full_scans = 0;
    Count positions_scanned = 0;
    Count frames_created = 0;
    std::size_t max_stack_size = 0;
    Count direct_batches = 0;
    Count direct_generated = 0;
    Count bulk_direct_batches = 0;
    std::size_t max_projection_depth = 0;
    Count physical_projections = 0, projection_nodes = 0, projection_segment_items = 0;
    Count projection_endpoints = 0, projection_build_nanoseconds = 0;
};

enum class DirectMode { Off, On };

class DfsMiner final {
public:
    explicit DfsMiner(DirectMode direct = DirectMode::On, ProjectionPolicy projection = ProjectionPolicy::Never) : direct_(direct), projection_(projection) {}
    // Searches the root's retained item universe. Build ItemOrder with a threshold
    // <= min_support (the CLI uses exactly min_support). Projection policy is explicit.
    MiningStats run(ConditionalView root, Count min_support, CandidateSink& sink, const DescriptionPolicy* policy = nullptr) const;
private:
    DirectMode direct_;
    ProjectionPolicy projection_;
};

// Identical stdout summary for enumerate and count-only; positive lengths only.
void write_length_counts(std::ostream& output, std::span<const Count> histogram);
} // namespace patriciasd
