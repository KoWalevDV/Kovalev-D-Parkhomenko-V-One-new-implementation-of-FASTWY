#pragma once
#include "types.hpp"
#include <filesystem>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace patriciasd {
using Transaction = std::vector<ItemId>;

class FeatureSchema {
public:
    explicit FeatureSchema(std::unordered_map<ItemId, FeatureId> items);
    FeatureId feature(ItemId item) const;
    std::size_t size() const noexcept { return items_.size(); }
    std::size_t feature_count() const noexcept;
private:
    std::unordered_map<ItemId, FeatureId> items_;
    std::size_t feature_count_ = 0;
};

class Dataset {
public:
    Dataset(std::vector<Transaction> transactions,
            std::optional<std::vector<std::uint8_t>> labels = std::nullopt,
            std::optional<FeatureSchema> schema = std::nullopt);
    const std::vector<Transaction>& transactions() const noexcept { return transactions_; }
    bool has_labels() const noexcept { return labels_.has_value(); }
    std::span<const std::uint8_t> labels() const noexcept;
    const std::optional<FeatureSchema>& schema() const noexcept { return schema_; }
    Population population() const noexcept { return population_; }
    Counts row_mass(std::size_t row) const;
private:
    std::vector<Transaction> transactions_;
    std::optional<std::vector<std::uint8_t>> labels_;
    std::optional<FeatureSchema> schema_;
    Population population_;
};

struct InputPaths {
    std::filesystem::path transactions;
    std::filesystem::path labels;
    std::filesystem::path mapping;
};

class DatasetLoader {
public:
    Dataset load_fim(const std::filesystem::path& transactions) const;
    Dataset load_labeled(const std::filesystem::path& transactions,
                         const std::filesystem::path& labels) const;
    Dataset load_sd(const InputPaths& paths) const; // loads/validates data only; no SD search
};
} // namespace patriciasd
