#include "patriciasd/projection.hpp"
#include <chrono>
namespace patriciasd {
ProjectionResult ProjectionBuilder::materialize(const CountedView& source, Count minimum, const DescriptionPolicy* policy, std::span<const ItemId> prefix) const {
    const auto start = std::chrono::steady_clock::now();
    std::vector<std::pair<ItemId, Counts>> supports;
    for (const auto& e : source.items().entries())
        if (!policy || policy->allows(prefix, e.external_id)) supports.emplace_back(e.external_id, e.support);
    const auto order = ItemOrder::from_supports(supports, minimum);
    PatriciaTrieBuilder builder(order);
    const auto& old = source.view().trie();
    for (const auto& endpoint : source.view().endpoints()) {
        std::vector<ItemId> path;
        auto id = endpoint.node;
        auto length = static_cast<std::size_t>(endpoint.prefix_length);
        while (id != invalid_node) {
            const auto& node = old.node(id);
            for (std::size_t i = 0; i < length; ++i) {
                const auto rank = node.segment[i];
                if (rank < source.view().rank_limit()) path.push_back(old.order().external(rank));
            }
            id = node.parent;
            if (id != invalid_node) length = old.node(id).segment.size();
        }
        builder.insert(order.encode(path), endpoint.mass);
    }
    auto tree = std::move(builder).freeze();
    if (tree->node(0).subtree != source.view().coverage()) throw std::logic_error("Projection coverage changed");
    for (Rank r = 0; r < order.size(); ++r)
        if (tree->item(r).support != order.support(r)) throw std::logic_error("Projection support changed");
    ProjectionStats stats;
    stats.nodes = tree->node_count(); stats.endpoints = source.view().endpoints().size();
    for (const auto& node : tree->nodes()) stats.segment_items += node.segment.size();
    stats.build_nanoseconds = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count());
    return {ConditionalView::initial(std::move(tree)), stats};
}
}
