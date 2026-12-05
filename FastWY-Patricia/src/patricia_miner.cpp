#include "patricia_miner.hpp"

#include "patriciasd/patricia_trie.hpp"

#include <bit>
#include <algorithm>
#include <limits>
#include <map>
#include <stdexcept>
#include <unordered_map>

namespace {
template<class Visitor>
void for_each_bit(const Bits& bits, Visitor visit) {
    for (std::size_t word = 0; word < bits.size(); ++word) {
        for (auto remaining = bits[word]; remaining; remaining &= remaining - 1) {
            visit(word * 64 + std::countr_zero(remaining));
        }
    }
}

void set_bit(Bits& bits, std::size_t position) {
    bits[position / 64] |= std::uint64_t{1} << (position % 64);
}
} // namespace

PatriciaMiner::PatriciaMiner(const Dataset& data, bool hash, bool profile, bool legacy_map)
    : original_size_(data.size), original_words_(data.labels.size()), profile_(profile) {
    using namespace patriciasd;
    if (data.features.size() > std::numeric_limits<ItemId>::max()) {
        throw std::invalid_argument("Too many items for Patricia trie");
    }
    std::vector<Transaction> transactions(data.size);
    for (std::size_t item = 0; item < data.features.size(); ++item) {
        for_each_bit(data.features[item], [&](std::size_t row) {
            transactions[row].push_back(static_cast<ItemId>(item));
        });
    }
    std::vector<std::pair<Transaction, std::vector<std::size_t>>> ordered;
    const auto append = [&](const Transaction& items, std::vector<std::size_t> members) {
        for (auto item : items) set_bit(compressed_.features[item], rows_.size());
        if (members.size() > 1) set_bit(repeated_, rows_.size());
        rows_.push_back(std::move(members));
    };
    const auto allocate = [&](std::size_t groups) {
        compressed_.size = groups;
        compressed_.labels.resize((groups + 63) / 64);
        compressed_.features.assign(data.features.size(), Bits(compressed_.labels.size()));
        repeated_.resize(compressed_.labels.size());
        rows_.reserve(groups);
    };
    const auto make_index = [&]() {
        std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) {
            return a.second.front() < b.second.front();
        });
        allocate(ordered.size());
        for (auto& [items, members] : ordered) append(items, std::move(members));
    };
    if (hash) {
        struct TransactionHash {
            std::size_t operator()(const Transaction& values) const noexcept {
                std::size_t result = 0;
                for (auto value : values) result ^= value + 0x9e3779b9U + (result << 6) + (result >> 2);
                return result;
            }
        };
        std::unordered_map<Transaction, std::vector<std::size_t>, TransactionHash> groups;
        for (std::size_t row = 0; row < data.size; ++row) {
            groups[std::move(transactions[row])].push_back(row);
        }
        ordered.reserve(groups.size());
        for (auto& [items, members] : groups) ordered.emplace_back(items, std::move(members));
        make_index();
        return;
    }
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    const patriciasd::Dataset input(std::move(transactions));
    const auto order = ItemOrder::from_dataset(input);
    ValidatedInitialEncoder encoder(order, input);
    PatriciaTrieBuilder builder(order);
    std::map<std::vector<Rank>, std::vector<std::size_t>> original_rows;
    for (std::size_t row = 0; row < data.size; ++row) {
        const auto ranks = encoder.encode(row);
        if (legacy_map) {
            builder.insert(ranks, {1, 0});
            original_rows[std::vector<Rank>(ranks.begin(), ranks.end())].push_back(row);
        } else {
            builder.insert(ranks, {1, 0}, row);
        }
    }
    const auto trie = std::move(builder).freeze();
    trie_ms_ = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    nodes_ = trie->node_count();
    ordered.reserve(legacy_map ? original_rows.size() : trie->node_count());

    // Терминал представляет уникальную транзакцию. Пустая транзакция заканчивается
    // в корне, а короткая транзакция может закончиться во внутренней вершине.
    for (std::size_t node = 0; node < nodes_; ++node) {
        const auto id = static_cast<NodeId>(node);
        const auto multiplicity = trie->node(id).terminal.total;
        if (multiplicity == 0) {
            continue;
        }
        std::vector<Rank> reverse_path;
        for (auto current = id; current != invalid_node; current = trie->node(current).parent) {
            const auto& segment = trie->node(current).segment;
            reverse_path.insert(reverse_path.end(), segment.rbegin(), segment.rend());
        }
        const std::vector<Rank> path(reverse_path.rbegin(), reverse_path.rend());
        auto members = legacy_map ? std::move(original_rows.at(path)) : trie->node(id).rows;
        if (members.size() != multiplicity) {
            throw std::logic_error("Patricia terminal multiplicity mismatch");
        }
        Transaction items;
        items.reserve(path.size());
        for (auto rank : path) items.push_back(trie->order().external(rank));
        ordered.emplace_back(std::move(items), std::move(members));
    }
    std::size_t indexed_rows = 0;
    for (const auto& group : ordered) indexed_rows += group.second.size();
    if (indexed_rows != data.size) throw std::logic_error("Missing Patricia rows");
    make_index();
}

std::size_t PatriciaMiner::index_bytes() const {
    auto bytes = (compressed_.labels.capacity() + repeated_.capacity()) * sizeof(Bits::value_type)
        + compressed_.features.capacity() * sizeof(Bits)
        + rows_.capacity() * sizeof(std::vector<std::size_t>);
    for (const auto& feature : compressed_.features) bytes += feature.capacity() * sizeof(Bits::value_type);
    for (const auto& group : rows_) bytes += group.capacity() * sizeof(std::size_t);
    return bytes;
}

std::size_t PatriciaMiner::support(const Bits& coverage) const {
    std::size_t result = 0;
    for (std::size_t word = 0; word < coverage.size(); ++word) {
        result += std::popcount(coverage[word]);
        for (auto duplicates = coverage[word] & repeated_[word]; duplicates; duplicates &= duplicates - 1) {
            const auto group = word * 64 + std::countr_zero(duplicates);
            result += rows_[group].size() - 1;
        }
    }
    return result;
}

Bits PatriciaMiner::expand(const Bits& coverage) const {
    using Clock = std::chrono::steady_clock;
    const auto start = profile_ ? Clock::now() : Clock::time_point{};
    Bits original(original_words_);
    for_each_bit(coverage, [&](std::size_t group) {
        for (const auto row : rows_[group]) {
            set_bit(original, row);
        }
    });
    if (profile_) expand_time_ += Clock::now() - start;
    return original;
}
