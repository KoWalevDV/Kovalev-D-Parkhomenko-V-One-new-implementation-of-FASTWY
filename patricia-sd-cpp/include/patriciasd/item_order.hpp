#pragma once
#include "dataset.hpp"
#include <unordered_map>

namespace patriciasd {
class ItemOrder {
public:
    static ItemOrder from_supports(std::span<const std::pair<ItemId, Counts>> supports, Count min_support = 1);
    static ItemOrder from_dataset(const Dataset& dataset, Count min_support = 1);
    std::size_t size() const noexcept { return external_ids_.size(); }
    bool contains(ItemId external) const noexcept;
    Rank rank(ItemId external) const;
    ItemId external(Rank rank) const;
    Counts support(Rank rank) const;
    std::vector<Rank> encode(std::span<const ItemId> transaction) const;
private:
    friend class ValidatedInitialEncoder;
    std::vector<ItemId> external_ids_;
    std::vector<Counts> supports_;
    std::unordered_map<ItemId, Rank> ranks_;
};

// Initial build only: Dataset construction/loader guarantees sorted unique rows.
// Both referenced objects must outlive the encoder. No arbitrary span is accepted.
class ValidatedInitialEncoder final {
public:
    ValidatedInitialEncoder(const ItemOrder& order, const Dataset& dataset);
    ValidatedInitialEncoder(ItemOrder&&, const Dataset&) = delete;
    ValidatedInitialEncoder(const ItemOrder&, Dataset&&) = delete;
    ValidatedInitialEncoder(const ValidatedInitialEncoder&) = delete;
    ValidatedInitialEncoder& operator=(const ValidatedInitialEncoder&) = delete;
    // Borrowed result is valid only until the next encode call or destruction.
    // PatriciaTrieBuilder::insert copies the ranks; it must consume the span now.
    std::span<const Rank> encode(std::size_t row);
private:
    const ItemOrder& order_;
    const Dataset& dataset_;
    std::vector<Rank> buffer_;
};
} // namespace patriciasd
