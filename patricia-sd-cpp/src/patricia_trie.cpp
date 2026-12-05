#include "patriciasd/patricia_trie.hpp"
#include <algorithm>
#include <limits>

namespace patriciasd {
PatriciaTrieBuilder::PatriciaTrieBuilder(ItemOrder order) : order_(std::move(order)) {
    append(MutableNode{});
}
NodeId PatriciaTrieBuilder::append(MutableNode node) {
    if (nodes_.size() >= invalid_node) throw std::overflow_error("NodeId capacity exceeded");
    const auto capacity = nodes_.capacity();
    const auto id = static_cast<NodeId>(nodes_.size());
    nodes_.push_back(std::move(node));
    if (nodes_.capacity() != capacity) ++stats_.arena_reallocations;
    return id;
}
NodeId PatriciaTrieBuilder::split(NodeId id, std::size_t length, std::span<const Rank> incoming, Counts mass) {
    // All owned objects are moved into locals; no arena reference survives append().
    auto old = std::move(nodes_[id]);
    MutableNode prefix;
    prefix.segment.assign(old.segment.begin(), old.segment.begin() + static_cast<std::ptrdiff_t>(length));
    prefix.parent = old.parent;
    prefix.subtree = old.subtree + mass;
    MutableNode tail;
    tail.segment.assign(old.segment.begin() + static_cast<std::ptrdiff_t>(length), old.segment.end());
    tail.parent = id; tail.subtree = old.subtree; tail.terminal = old.terminal;
    tail.children = std::move(old.children);
    tail.rows = std::move(old.rows);
    const auto first = tail.segment.front();
    const auto tail_id = append(std::move(tail));
    for (const auto& edge : nodes_[tail_id].children) nodes_[edge.node].parent = tail_id;
    prefix.children.push_back({first, tail_id});
    NodeId terminal = id;
    if (incoming.empty()) {
        prefix.terminal = mass;
        ++stats_.prefix_splits;
    } else {
        MutableNode fresh;
        fresh.segment.assign(incoming.begin(), incoming.end());
        fresh.parent = id; fresh.subtree = fresh.terminal = mass;
        const auto new_id = append(std::move(fresh));
        terminal = new_id;
        prefix.children.push_back({incoming.front(), new_id});
        std::sort(prefix.children.begin(), prefix.children.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        ++stats_.divergence_splits;
    }
    nodes_[id] = std::move(prefix);
    return terminal;
}
void PatriciaTrieBuilder::insert(std::span<const Rank> transaction, Counts mass,
                                 std::optional<std::size_t> row) {
    if (frozen_) throw std::logic_error("Builder already frozen");
    mass.validate();
    if (mass.total == 0) throw std::invalid_argument("Insertion multiplicity must be positive");
    if (transaction.size() > std::numeric_limits<std::uint32_t>::max()) throw std::overflow_error("Segment offset capacity exceeded");
    for (std::size_t i = 0; i < transaction.size(); ++i) {
        if (transaction[i] >= order_.size() || (i && transaction[i - 1] >= transaction[i]))
            throw std::invalid_argument("Expected strictly increasing known ranks");
    }
    // Check the root first: every other updated count is bounded by this sum.
    nodes_[0].subtree += mass;
    NodeId parent = 0;
    std::size_t pos = 0;
    while (pos < transaction.size()) {
        const auto& edges = nodes_[parent].children;
        const auto edge = std::lower_bound(edges.begin(), edges.end(), transaction[pos], [](const auto& a, Rank value) { return a.first < value; });
        const auto index = static_cast<std::size_t>(edge - edges.begin());
        if (edge == edges.end() || edge->first != transaction[pos]) {
            MutableNode fresh;
            fresh.segment.assign(transaction.begin() + static_cast<std::ptrdiff_t>(pos), transaction.end());
            fresh.parent = parent; fresh.subtree = fresh.terminal = mass;
            const auto id = append(std::move(fresh));
            if (row) nodes_[id].rows.push_back(*row);
            auto& updated = nodes_[parent].children;
            updated.insert(updated.begin() + static_cast<std::ptrdiff_t>(index), {transaction[pos], id});
            return;
        }
        const auto id = edge->node;
        const auto& segment = nodes_[id].segment;
        std::size_t matched = 0;
        while (matched < segment.size() && pos + matched < transaction.size() && segment[matched] == transaction[pos + matched]) ++matched;
        if (matched < segment.size()) {
            const auto terminal = split(id, matched, transaction.subspan(pos + matched), mass);
            if (row) nodes_[terminal].rows.push_back(*row);
            return;
        }
        nodes_[id].subtree += mass;
        pos += matched;
        parent = id;
    }
    nodes_[parent].terminal += mass;
    if (row) nodes_[parent].rows.push_back(*row);
}

std::shared_ptr<const PatriciaTrie> PatriciaTrieBuilder::freeze() && {
    if (frozen_) throw std::logic_error("Builder already frozen");
    std::vector<NodeId> queue{0};
    std::vector<bool> seen(nodes_.size()); seen[0] = true;
    std::vector<std::uint32_t> depths(nodes_.size());
    for (std::size_t q = 0; q < queue.size(); ++q) {
        const auto id = queue[q];
        const auto& node = nodes_[id];
        node.subtree.validate(); node.terminal.validate();
        if (id == 0 && (!node.segment.empty() || node.parent != invalid_node)) throw std::logic_error("Invalid root");
        if (id != 0 && (node.segment.empty() || (node.children.size() == 1 && node.terminal.total == 0)))
            throw std::logic_error("Uncompressed or empty segment");
        if (!std::is_sorted(node.segment.begin(), node.segment.end()) || std::adjacent_find(node.segment.begin(), node.segment.end()) != node.segment.end())
            throw std::logic_error("Invalid segment ranks");
        Counts sum = node.terminal;
        Rank previous = 0;
        bool first = true;
        for (const auto& edge : node.children) {
            if (edge.node >= nodes_.size() || seen[edge.node]) throw std::logic_error("Invalid/cyclic child");
            const auto& child = nodes_[edge.node];
            if (child.parent != id || child.segment.empty() || child.segment.front() != edge.first || (!first && previous >= edge.first))
                throw std::logic_error("Invalid child edge");
            if (!node.segment.empty() && node.segment.back() >= edge.first) throw std::logic_error("Path ranks are not increasing");
            first = false; previous = edge.first;
            sum += child.subtree;
            if (depths[id] == std::numeric_limits<std::uint32_t>::max()) throw std::overflow_error("Node depth capacity exceeded");
            depths[edge.node] = depths[id] + 1;
            seen[edge.node] = true; queue.push_back(edge.node);
        }
        if (sum != node.subtree) throw std::logic_error("subtree != terminal + children");
    }
    if (queue.size() != nodes_.size()) throw std::logic_error("Unreachable nodes");
    std::vector<FrozenNode> frozen;
    frozen.reserve(nodes_.size());
    for (std::size_t i = 0; i < nodes_.size(); ++i) {
        auto& node = nodes_[i];
        frozen.push_back({std::move(node.segment), node.parent, node.subtree, node.terminal,
                          depths[i], std::move(node.rows)});
    }
    frozen_ = true;
    nodes_.clear(); // release builder-only child vectors
    return std::shared_ptr<const PatriciaTrie>(new PatriciaTrie(std::move(order_), std::move(frozen), stats_));
}
PatriciaTrie::PatriciaTrie(ItemOrder order, std::vector<FrozenNode> nodes, BuildStats stats)
    : order_(std::move(order)), nodes_(std::move(nodes)), stats_(stats) {
    items_.reserve(order_.size());
    for (std::size_t r = 0; r < order_.size(); ++r) {
        const auto rank = static_cast<Rank>(r);
        items_.push_back({order_.external(rank), rank, {}, {}});
    }
    for (std::size_t n = 1; n < nodes_.size(); ++n) {
        const auto& node = nodes_[n];
        for (std::size_t offset = 0; offset < node.segment.size(); ++offset) {
            auto& entry = items_.at(node.segment[offset]);
            entry.support += node.subtree;
            entry.occurrences.push_back({static_cast<NodeId>(n), static_cast<std::uint32_t>(offset)});
        }
    }
}
const FrozenNode& PatriciaTrie::node(NodeId id) const { return nodes_.at(id); }
const FrozenItemEntry& PatriciaTrie::item(Rank rank) const { return items_.at(rank); }
std::span<const OccurrenceRef> PatriciaTrie::occurrences(Rank rank) const { return item(rank).occurrences; }
} // namespace patriciasd
