#include "patriciasd/item_order.hpp"
#include <algorithm>
#include <limits>

namespace patriciasd {
ItemOrder ItemOrder::from_dataset(const Dataset& dataset, Count min_support) {
    if (min_support == 0) throw std::invalid_argument("min_support must be positive");
    std::unordered_map<ItemId, Counts> counts;
    for (std::size_t r = 0; r < dataset.transactions().size(); ++r)
        for (const auto item : dataset.transactions()[r]) counts[item] += dataset.row_mass(r);
    std::vector<std::pair<ItemId, Counts>> entries(counts.begin(), counts.end());
    return from_supports(entries, min_support);
}
ItemOrder ItemOrder::from_supports(std::span<const std::pair<ItemId, Counts>> counts, Count min_support) {
    if (!min_support) throw std::invalid_argument("min_support must be positive");
    std::vector<std::pair<ItemId, Counts>> frequent;
    for (const auto& [id, count] : counts) if (count.total >= min_support) frequent.emplace_back(id, count);
    std::sort(frequent.begin(), frequent.end(), [](const auto& a, const auto& b) {
        if (a.second.total != b.second.total) return a.second.total > b.second.total;
        return a.first < b.first;
    });
    if (frequent.size() > std::numeric_limits<Rank>::max()) throw std::overflow_error("Too many item ranks");
    ItemOrder result;
    for (const auto& [id, count] : frequent) {
        const auto rank = static_cast<Rank>(result.external_ids_.size());
        count.validate();
        if (!result.ranks_.emplace(id, rank).second) throw std::invalid_argument("Duplicate support ID");
        result.external_ids_.push_back(id);
        result.supports_.push_back(count);
    }
    return result;
}
bool ItemOrder::contains(ItemId external) const noexcept { return ranks_.contains(external); }
Rank ItemOrder::rank(ItemId external) const { return ranks_.at(external); }
ItemId ItemOrder::external(Rank rank) const { return external_ids_.at(rank); }
Counts ItemOrder::support(Rank rank) const { return supports_.at(rank); }
std::vector<Rank> ItemOrder::encode(std::span<const ItemId> transaction) const {
    std::vector<ItemId> unique(transaction.begin(), transaction.end());
    std::sort(unique.begin(), unique.end());
    if (std::adjacent_find(unique.begin(), unique.end()) != unique.end()) throw std::invalid_argument("Duplicate item in encoding input");
    std::vector<Rank> result;
    for (const auto item : unique) if (contains(item)) result.push_back(rank(item));
    std::sort(result.begin(), result.end());
    return result;
}

ValidatedInitialEncoder::ValidatedInitialEncoder(const ItemOrder& order, const Dataset& dataset)
    : order_(order), dataset_(dataset) {
    std::size_t maximum = 0;
    for (const auto& row : dataset.transactions()) maximum = std::max(maximum, row.size());
    buffer_.reserve(maximum);
}
std::span<const Rank> ValidatedInitialEncoder::encode(std::size_t row) {
    buffer_.clear();
    const auto& transaction = dataset_.transactions().at(row);
    for (const auto item : transaction) {
        const auto found = order_.ranks_.find(item);
        if (found != order_.ranks_.end()) buffer_.push_back(found->second);
    }
    std::sort(buffer_.begin(), buffer_.end());
    return buffer_;
}
} // namespace patriciasd
