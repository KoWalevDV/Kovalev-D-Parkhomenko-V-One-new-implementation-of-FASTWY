#pragma once
#include "patricia_trie.hpp"
#include <optional>

namespace patriciasd {
struct WeightedOccurrence {
    OccurrenceRef position;
    Counts mass;
    bool operator==(const WeightedOccurrence&) const = default;
};
struct PrefixEndpoint {
    NodeId node;
    std::uint32_t prefix_length;
    Counts mass;
    bool operator==(const PrefixEndpoint&) const = default;
};
struct ItemEntry {
    ItemId external_id;
    Rank rank;
    Counts support;
    std::vector<WeightedOccurrence> occurrences;
};

namespace detail { struct ConditionalViewState; }

class ConditionalView final {
public:
    static ConditionalView initial(std::shared_ptr<const PatriciaTrie> trie);
    // Explicit low-level weighted-prefix input. Caller supplies disjoint groups.
    // Coordinate duplicates are coalesced; count/geometry invariants are checked.
    static ConditionalView from_endpoints(std::shared_ptr<const PatriciaTrie> trie,
        std::vector<PrefixEndpoint> endpoints, Counts coverage,
        std::optional<std::size_t> rank_limit = std::nullopt);
    const PatriciaTrie& trie() const noexcept;
    Counts coverage() const noexcept;
    std::size_t rank_limit() const noexcept; // only ranks strictly below this bound
    std::span<const PrefixEndpoint> endpoints() const noexcept;
private:
    friend class CountedView;
    explicit ConditionalView(std::shared_ptr<const detail::ConditionalViewState> state);
    std::shared_ptr<const detail::ConditionalViewState> state_;
};

class ItemList final {
public:
    std::span<const ItemEntry> entries() const noexcept { return entries_; }
    const ItemEntry* find(Rank rank) const noexcept;
private:
    friend class ConditionalCounter;
    std::vector<ItemEntry> entries_; // dense [0, rank_limit), includes zero supports
};

struct CountingStats {
    std::size_t endpoint_events = 0;
    std::size_t touched_nodes = 0;
    std::size_t node_full_scans = 0;
    std::size_t positions_scanned = 0;
    std::size_t parent_transfers = 0;
    Counts root_mass;
};

class CountingScratch final {
public:
    const CountingStats& stats() const noexcept { return stats_; }
    std::size_t full_scans(NodeId node) const noexcept;
private:
    friend class ConditionalCounter;
    friend struct CountingScratchTestAccess;
    struct NodeScratch {
        std::vector<Counts> arrivals;
        std::uint64_t generation = 0;
        std::size_t scans = 0;
    };
    struct ScheduledNode { NodeId node; std::uint32_t depth; };
    // Only owned numeric buffers survive a count, never a tree or borrowed pointer.
    // A fresh generation resets each touched slot even when NodeIds belong to a new trie.
    std::vector<NodeScratch> nodes_;
    std::vector<ScheduledNode> schedule_;
    std::uint64_t generation_ = 0;
    CountingStats stats_;
};

class CountedView final {
public:
    const ConditionalView& view() const noexcept { return view_; }
    const ItemList& items() const noexcept { return items_; }
    const CountingStats& stats() const noexcept { return stats_; }
    // Selection is by rank from THIS result, never from a foreign/mutable ItemEntry.
    ConditionalView condition_on(Rank rank) const;
private:
    friend class ConditionalCounter;
    CountedView(ConditionalView view, ItemList items, CountingStats stats);
    ConditionalView view_;
    ItemList items_;
    CountingStats stats_;
};

class ConditionalCounter final {
public:
    CountedView count(const ConditionalView& view, CountingScratch& scratch) const;
};
} // namespace patriciasd
