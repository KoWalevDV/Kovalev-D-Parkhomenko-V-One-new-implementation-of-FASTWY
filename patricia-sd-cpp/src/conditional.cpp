#include "patriciasd/conditional.hpp"
#include <algorithm>
#include <limits>

namespace patriciasd {
namespace detail {
struct ConditionalViewState {
    std::shared_ptr<const PatriciaTrie> trie;
    std::vector<PrefixEndpoint> endpoints;
    Counts coverage;
    std::size_t rank_limit;
};
} // namespace detail
namespace {
bool submass(Counts value, Counts bound) {
    value.validate(); bound.validate();
    return value.positive <= bound.positive
        && value.total - value.positive <= bound.total - bound.positive;
}
bool endpoint_less(const PrefixEndpoint& a, const PrefixEndpoint& b) {
    if (a.node != b.node) return a.node < b.node;
    return a.prefix_length < b.prefix_length;
}
bool occurrence_less(const WeightedOccurrence& a, const WeightedOccurrence& b) {
    if (a.position.node != b.position.node) return a.position.node < b.position.node;
    return a.position.offset < b.position.offset;
}
} // namespace

ConditionalView::ConditionalView(std::shared_ptr<const detail::ConditionalViewState> state)
    : state_(std::move(state)) {}
const PatriciaTrie& ConditionalView::trie() const noexcept { return *state_->trie; }
Counts ConditionalView::coverage() const noexcept { return state_->coverage; }
std::size_t ConditionalView::rank_limit() const noexcept { return state_->rank_limit; }
std::span<const PrefixEndpoint> ConditionalView::endpoints() const noexcept { return state_->endpoints; }

ConditionalView ConditionalView::initial(std::shared_ptr<const PatriciaTrie> trie) {
    if (!trie) throw std::invalid_argument("ConditionalView requires a trie");
    std::vector<PrefixEndpoint> endpoints;
    for (std::size_t n = 0; n < trie->node_count(); ++n) {
        const auto& node = trie->node(static_cast<NodeId>(n));
        if (node.terminal.total)
            endpoints.push_back({static_cast<NodeId>(n), static_cast<std::uint32_t>(node.segment.size()), node.terminal});
    }
    const auto coverage = trie->node(0).subtree;
    return from_endpoints(std::move(trie), std::move(endpoints), coverage);
}
ConditionalView ConditionalView::from_endpoints(std::shared_ptr<const PatriciaTrie> trie,
    std::vector<PrefixEndpoint> endpoints, Counts coverage, std::optional<std::size_t> rank_limit) {
    if (!trie) throw std::invalid_argument("ConditionalView requires a trie");
    coverage.validate();
    const auto limit = rank_limit.value_or(trie->order().size());
    if (limit > trie->order().size()) throw std::invalid_argument("Conditional rank limit out of range");
    if (!submass(coverage, trie->node(0).subtree)) throw std::invalid_argument("Coverage exceeds original class masses");
    Counts sum;
    for (const auto& endpoint : endpoints) {
        const auto& node = trie->node(endpoint.node);
        if (endpoint.prefix_length > node.segment.size()) throw std::invalid_argument("Endpoint beyond segment");
        endpoint.mass.validate();
        sum += endpoint.mass;
    }
    if (sum != coverage) throw std::invalid_argument("Endpoint masses do not sum to coverage");
    std::sort(endpoints.begin(), endpoints.end(), endpoint_less);
    std::vector<PrefixEndpoint> canonical;
    canonical.reserve(endpoints.size());
    for (const auto& endpoint : endpoints) {
        if (endpoint.mass.total == 0) continue;
        if (!canonical.empty() && canonical.back().node == endpoint.node
            && canonical.back().prefix_length == endpoint.prefix_length) canonical.back().mass += endpoint.mass;
        else canonical.push_back(endpoint);
    }
    return ConditionalView(std::make_shared<const detail::ConditionalViewState>(
        detail::ConditionalViewState{std::move(trie), std::move(canonical), coverage, limit}));
}

const ItemEntry* ItemList::find(Rank rank) const noexcept {
    return rank < entries_.size() ? &entries_[rank] : nullptr;
}
std::size_t CountingScratch::full_scans(NodeId node) const noexcept {
    return node < nodes_.size() && generation_ != 0 && nodes_[node].generation == generation_
        ? nodes_[node].scans : 0;
}
CountedView::CountedView(ConditionalView view, ItemList items, CountingStats stats)
    : view_(std::move(view)), items_(std::move(items)), stats_(stats) {}
ConditionalView CountedView::condition_on(Rank rank) const {
    const auto* selected = items_.find(rank);
    if (!selected) throw std::invalid_argument("Selected rank is not available in this view");
    std::vector<PrefixEndpoint> endpoints;
    endpoints.reserve(selected->occurrences.size());
    for (const auto& occurrence : selected->occurrences)
        endpoints.push_back({occurrence.position.node, occurrence.position.offset, occurrence.mass});
    return ConditionalView::from_endpoints(view_.state_->trie, std::move(endpoints), selected->support, rank);
}

CountedView ConditionalCounter::count(const ConditionalView& view, CountingScratch& scratch) const {
    // A scratch may be reused on any tree, including after an exception.
    scratch.schedule_.clear(); scratch.stats_ = {};
    if (scratch.generation_ == std::numeric_limits<std::uint64_t>::max()) {
        for (auto& state : scratch.nodes_) state.generation = 0;
        scratch.generation_ = 1;
    } else {
        ++scratch.generation_;
    }
    const auto& trie = view.trie();
    // Shrinking releases out-of-domain arrivals; growing preserves reusable buffers.
    // No trie identity is cached: geometry/depth are read from this count's trie.
    scratch.nodes_.resize(trie.node_count());
    ItemList items;
    items.entries_.reserve(view.rank_limit());
    for (std::size_t r = 0; r < view.rank_limit(); ++r) {
        const auto rank = static_cast<Rank>(r);
        const auto& base = trie.item(rank); // existing frozen IL, no raw Dataset access
        items.entries_.push_back({base.external_id, rank, {}, {}});
    }

    for (const auto& endpoint : view.endpoints()) {
        auto node = endpoint.node;
        while (node != invalid_node) {
            auto& state = scratch.nodes_.at(node);
            if (state.generation == scratch.generation_) break;
            const auto& frozen = trie.node(node);
            state.arrivals.resize(frozen.segment.size() + 1);
            std::fill(state.arrivals.begin(), state.arrivals.end(), Counts{});
            state.scans = 0;
            state.generation = scratch.generation_;
            scratch.schedule_.push_back({node, frozen.depth});
            node = frozen.parent;
        }
        scratch.nodes_.at(endpoint.node).arrivals[endpoint.prefix_length] += endpoint.mass;
        ++scratch.stats_.endpoint_events;
    }
    std::sort(scratch.schedule_.begin(), scratch.schedule_.end(), [](const auto& a, const auto& b) {
        return a.depth != b.depth ? a.depth > b.depth : a.node < b.node;
    });
    scratch.stats_.touched_nodes = scratch.schedule_.size();

    for (const auto scheduled : scratch.schedule_) {
        const auto id = scheduled.node;
        const auto& node = trie.node(id);
        auto& state = scratch.nodes_.at(id);
        if (++state.scans != 1) throw std::logic_error("Conditional segment scanned twice");
        ++scratch.stats_.node_full_scans;
        Counts running;
        for (std::size_t b = node.segment.size();; --b) {
            running += state.arrivals[b];
            if (b == 0) break; // these arrivals belong to the parent prefix only
            ++scratch.stats_.positions_scanned;
            if (!submass(running, node.subtree)) throw std::invalid_argument("Conditional position exceeds original class masses");
            const auto rank = node.segment[b - 1];
            if (rank < view.rank_limit() && running.total) {
                auto& entry = items.entries_[rank];
                entry.support += running;
                entry.occurrences.push_back({{id, static_cast<std::uint32_t>(b - 1)}, running});
            }
        }
        if (node.parent == invalid_node) scratch.stats_.root_mass = running;
        else {
            const auto length = trie.node(node.parent).segment.size();
            scratch.nodes_.at(node.parent).arrivals[length] += running;
            ++scratch.stats_.parent_transfers;
        }
    }
    if (scratch.stats_.root_mass != view.coverage()) throw std::logic_error("Conditional root mass differs from coverage");

    for (auto& entry : items.entries_) {
        std::sort(entry.occurrences.begin(), entry.occurrences.end(), occurrence_less);
        Counts sum;
        std::optional<OccurrenceRef> previous;
        for (const auto& occurrence : entry.occurrences) {
            if (previous && *previous == occurrence.position) throw std::logic_error("Duplicate weighted occurrence");
            if (trie.node(occurrence.position.node).segment.at(occurrence.position.offset) != entry.rank)
                throw std::logic_error("Wrong conditional occurrence rank");
            previous = occurrence.position;
            sum += occurrence.mass;
        }
        if (sum != entry.support) throw std::logic_error("Occurrence sum differs from support");
        if (!submass(entry.support, view.coverage()) || !submass(entry.support, trie.item(entry.rank).support))
            throw std::invalid_argument("Conditional support exceeds coverage or original item class masses");
    }
    return CountedView(view, std::move(items), scratch.stats_);
}
} // namespace patriciasd
