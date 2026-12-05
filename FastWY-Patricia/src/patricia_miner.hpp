#pragma once

#include "fastwy.hpp"
#include <chrono>

class PatriciaMiner final : public Miner {
public:
    explicit PatriciaMiner(const Dataset& data, bool hash = false, bool profile = false,
                           bool legacy_map = false);
    void enumerate(std::size_t minimum, std::size_t maximum,
                   const PatternVisitor& visit) const override;
    std::size_t groups() const { return rows_.size(); }
    std::size_t nodes() const { return nodes_; }
    std::size_t index_bytes() const;
    double trie_ms() const { return trie_ms_; }
    double expand_ms() const { return expand_time_.count(); }

private:
    std::size_t support(const Bits& coverage) const;
    Bits expand(const Bits& coverage) const;

    Dataset compressed_{};
    std::vector<std::vector<std::size_t>> rows_;
    Bits repeated_;
    std::size_t original_size_;
    std::size_t original_words_;
    std::size_t nodes_ = 0;
    bool profile_;
    double trie_ms_ = 0;
    mutable std::chrono::duration<double, std::milli> expand_time_{};
};
