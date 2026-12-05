// Include the implementation to exercise its internal Fisher kernel directly.
#include "../src/fastwy.cpp"
#include "patriciasd/patricia_trie.hpp"

#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void check_terminal_rows_follow_splits() {
    using namespace patriciasd;
    const patriciasd::Dataset data({{0,1,2},{0,1,2},{0,1},{0,2},{}});
    const auto order = ItemOrder::from_dataset(data);
    PatriciaTrieBuilder builder(order);
    for (std::size_t i = 0; i < data.transactions().size(); ++i) {
        builder.insert(order.encode(data.transactions()[i]), {1,0}, i);
    }
    const auto tree = std::move(builder).freeze();
    std::map<Transaction, std::vector<std::size_t>> found;
    for (auto id = NodeId{0}; id < tree->node_count(); ++id) {
        const auto& terminal = tree->node(id);
        if (terminal.rows.empty()) continue;
        Transaction path;
        for (auto node = id; node != invalid_node; node = tree->node(node).parent) {
            for (Rank r : tree->node(node).segment) path.push_back(order.external(r));
        }
        std::sort(path.begin(), path.end());
        found.emplace(std::move(path), terminal.rows);
    }
    require(found == std::map<Transaction, std::vector<std::size_t>>{
            {{0,1,2},{0,1}}, {{0,1},{2}}, {{0,2},{3}}, {{},{4}}},
            "Row IDs must follow terminal moves during Patricia splits");
}

void check_patricia_coverages() {
    // Two bitmap words, repeated rows with different labels, an empty row,
    // and a transaction that is a proper prefix of another.
    Dataset data{70, {"A", "B", "C"}, {{}, {}, {}}, Bits(2)};
    for (auto& feature : data.features) {
        feature.resize(2);
    }
    for (std::size_t row = 0; row < data.size; ++row) {
        const auto mask = std::uint64_t{1} << (row % 64);
        for (std::size_t item = 0; item < data.features.size(); ++item) {
            if ((row % 7) & (std::size_t{1} << item)) {
                data.features[item][row / 64] |= mask;
            }
        }
        if (row % 2 == 0) {
            data.labels[row / 64] |= mask;
        }
    }
    const ClosedMiner original(data);
    const PatriciaMiner patricia(data);
    require(patricia.groups() == 7, "Wrong number of distinct transactions");
    for (std::size_t minimum = 1; minimum <= data.size; ++minimum) {
        std::map<Bits, std::vector<std::size_t>> expected;
        original.enumerate(minimum, data.size, [&](const Pattern& pattern) {
            expected.emplace(pattern.coverage, pattern.items);
        });
        patricia.enumerate(minimum, data.size, [&](const Pattern& pattern) {
            const auto found = expected.find(pattern.coverage);
            require(found != expected.end(), "Unexpected Patricia coverage");
            require(found->second == pattern.items, "Wrong Patricia closure");
            require(pattern.support == overlap(pattern.coverage, pattern.coverage),
                    "Wrong weighted Patricia support");
            expected.erase(found);
        });
        require(expected.empty(), "A Patricia coverage is missing");
    }
}

int main() {
    try {
        Fisher fisher(15, 7);
        const auto& tail = fisher.tail(5);
        require(std::fabs(std::exp(tail[5 - fisher.lower(5)]) - 45.0L / 6435) < 1e-14L,
                "Fisher right tail differs from exact fraction");
        for (std::size_t s = 1; s < 7; ++s) {
            require(fisher.best(s + 1) < fisher.best(s), "Tarone bound is not monotone");
        }
        Fisher large(8124, 3916);
        require(std::isfinite(large.tail(3916).back()) && large.tail(3916).back() < -1000,
                "Fisher logarithm lost an extremely small probability");

        Dataset data{4, {"A", "A_copy", "constant", "B"},
                     {{3}, {3}, {15}, {6}}, {3}};
        ClosedMiner miner(data);
        const std::map<std::uint64_t, std::vector<std::size_t>> expected{
            {3, {0, 1, 2}}, {15, {2}}, {6, {2, 3}}, {2, {0, 1, 2, 3}}
        };
        std::map<std::uint64_t, std::vector<std::size_t>> actual;
        miner.enumerate(1, 4, [&](const Pattern& pattern) {
            require(actual.emplace(pattern.coverage[0], pattern.items).second,
                    "Miner emitted duplicate coverage");
        });
        require(actual == expected, "Miner missed or incorrectly closed a coverage");
        miner.enumerate(2, 2, [&](const Pattern& pattern) {
            require(pattern.support == 2, "Miner violated support interval");
        });
        const auto permutations = exact_labels(data);
        require(permutations.size() == 6, "Wrong number of exact labelings");
        for (const auto& labels : permutations) {
            require(overlap(labels, labels) == 2, "Permutation changed positive count");
        }
        const auto result = fastwy(data, miner, std::vector<Bits>(20, data.labels));
        require(!std::isfinite(result.log_threshold) && result.findings.empty(),
                "A complete minimum tie should produce no admissible threshold");
        check_patricia_coverages();
        check_terminal_rows_follow_splits();
        std::cout << "PASS: Fisher, extreme probabilities, closed miner, permutations, threshold ties\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
