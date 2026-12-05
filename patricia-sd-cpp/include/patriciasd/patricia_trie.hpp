#pragma once
#include "item_order.hpp"
#include <memory>
#include <optional>

namespace patriciasd {
struct FrozenNode {
    std::vector<Rank> segment;
    NodeId parent = invalid_node;
    Counts subtree;
    Counts terminal;
    std::uint32_t depth = 0;
    std::vector<std::size_t> rows;
};
struct FrozenItemEntry {
    ItemId external_id;
    Rank rank;
    Counts support;
    std::vector<OccurrenceRef> occurrences;
};
struct BuildStats {
    std::size_t prefix_splits = 0;
    std::size_t divergence_splits = 0;
    std::size_t arena_reallocations = 0;
};

class PatriciaTrieBuilder;
class PatriciaTrie final {
public:
    PatriciaTrie(const PatriciaTrie&) = delete;
    PatriciaTrie& operator=(const PatriciaTrie&) = delete;
    const FrozenNode& node(NodeId id) const;
    std::span<const FrozenNode> nodes() const noexcept { return nodes_; }
    std::size_t node_count() const noexcept { return nodes_.size(); }
    const ItemOrder& order() const noexcept { return order_; }
    std::span<const OccurrenceRef> occurrences(Rank item) const;
    const FrozenItemEntry& item(Rank rank) const;
    const BuildStats& stats() const noexcept { return stats_; }
private:
    friend class PatriciaTrieBuilder;
    PatriciaTrie(ItemOrder order, std::vector<FrozenNode> nodes, BuildStats stats);
    ItemOrder order_;
    std::vector<FrozenNode> nodes_;
    std::vector<FrozenItemEntry> items_;
    BuildStats stats_;
};

class PatriciaTrieBuilder final {
public:
    explicit PatriciaTrieBuilder(ItemOrder order);
    PatriciaTrieBuilder(const PatriciaTrieBuilder&) = delete;
    PatriciaTrieBuilder& operator=(const PatriciaTrieBuilder&) = delete;
    void insert(std::span<const Rank> transaction, Counts multiplicity,
                std::optional<std::size_t> row = std::nullopt);
    std::shared_ptr<const PatriciaTrie> freeze() &&;
private:
    struct ChildEdge { Rank first; NodeId node; };
    struct MutableNode {
        std::vector<Rank> segment;
        NodeId parent = invalid_node;
        Counts subtree;
        Counts terminal;
        std::vector<ChildEdge> children;
        std::vector<std::size_t> rows;
    };
    NodeId append(MutableNode node);
    NodeId split(NodeId node, std::size_t length, std::span<const Rank> incoming, Counts mass);
    ItemOrder order_;
    std::vector<MutableNode> nodes_;
    BuildStats stats_;
    bool frozen_ = false;
};
} // namespace patriciasd
