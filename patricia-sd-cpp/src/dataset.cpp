#include "patriciasd/dataset.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>

namespace patriciasd {
namespace {
bool whitespace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f'; }
void remove_bom(std::string& line, std::size_t number) {
    if (number == 1 && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
}
std::ifstream open(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot open: " + path.string());
    return stream;
}
std::vector<Transaction> read_transactions(const std::filesystem::path& path) {
    auto stream = open(path);
    std::vector<Transaction> transactions;
    std::string line;
    std::size_t number = 0;
    while (std::getline(stream, line)) {
        remove_bom(line, ++number);
        Transaction row;
        std::size_t pos = 0;
        while (pos < line.size()) {
            if (whitespace(line[pos])) { ++pos; continue; }
            const auto start = pos;
            while (pos < line.size() && !whitespace(line[pos])) ++pos;
            ItemId item = 0;
            const auto [end, error] = std::from_chars(line.data() + start, line.data() + pos, item);
            if (error != std::errc{} || end != line.data() + pos)
                throw std::invalid_argument("Invalid item at transaction line " + std::to_string(number));
            row.push_back(item);
        }
        transactions.push_back(std::move(row));
    }
    if (stream.bad()) throw std::runtime_error("Error reading transactions");
    return transactions;
}
std::vector<std::uint8_t> read_labels(const std::filesystem::path& path) {
    auto stream = open(path);
    std::vector<std::uint8_t> labels;
    std::string line;
    std::size_t number = 0;
    while (std::getline(stream, line)) {
        remove_bom(line, ++number);
        std::string_view value(line);
        while (!value.empty() && whitespace(value.front())) value.remove_prefix(1);
        while (!value.empty() && whitespace(value.back())) value.remove_suffix(1);
        if (value != "0" && value != "1")
            throw std::invalid_argument("Invalid binary label at line " + std::to_string(number));
        labels.push_back(static_cast<std::uint8_t>(value[0] - '0'));
    }
    if (stream.bad()) throw std::runtime_error("Error reading labels");
    return labels;
}
Count unsigned_integer(const nlohmann::json& value) {
    if (value.is_number_unsigned()) return value.get<Count>();
    if (value.is_number_integer()) {
        const auto integer = value.get<std::int64_t>();
        if (integer >= 0) return static_cast<Count>(integer);
    }
    throw std::invalid_argument("Mapping requires nonnegative integral values");
}
} // namespace

FeatureSchema::FeatureSchema(std::unordered_map<ItemId, FeatureId> items) : items_(std::move(items)) {
    if (items_.empty()) throw std::invalid_argument("Empty feature schema");
    std::unordered_set<FeatureId> features;
    for (const auto& [item, feature] : items_) {
        if (item == 0 || feature == 0) throw std::invalid_argument("SD mapping IDs must be positive");
        features.insert(feature);
    }
    feature_count_ = features.size();
}
FeatureId FeatureSchema::feature(ItemId item) const { return items_.at(item); }
std::size_t FeatureSchema::feature_count() const noexcept { return feature_count_; }
Dataset::Dataset(std::vector<Transaction> transactions,
                 std::optional<std::vector<std::uint8_t>> labels,
                 std::optional<FeatureSchema> schema)
    : transactions_(std::move(transactions)), labels_(std::move(labels)), schema_(std::move(schema)) {
    if (transactions_.empty()) throw std::invalid_argument("Empty dataset");
    if (labels_ && labels_->size() != transactions_.size()) throw std::invalid_argument("Label/transaction row count mismatch");
    for (std::size_t r = 0; r < transactions_.size(); ++r) {
        auto& row = transactions_[r];
        std::sort(row.begin(), row.end());
        if (std::adjacent_find(row.begin(), row.end()) != row.end()) throw std::invalid_argument("Duplicate item in transaction");
        if (labels_ && labels_->at(r) > 1) throw std::invalid_argument("Labels must be binary");
        if (schema_) {
            std::unordered_set<FeatureId> used;
            for (const auto item : row)
                if (!used.insert(schema_->feature(item)).second) throw std::invalid_argument("Incompatible feature values in transaction");
        }
        population_ += Counts{1, labels_ ? labels_->at(r) : Count{0}};
    }
}
std::span<const std::uint8_t> Dataset::labels() const noexcept {
    if (!labels_) return {};
    return *labels_;
}
Counts Dataset::row_mass(std::size_t row) const {
    if (row >= transactions_.size()) throw std::out_of_range("Dataset row");
    return {1, labels_ ? labels_->at(row) : Count{0}};
}
Dataset DatasetLoader::load_fim(const std::filesystem::path& transactions) const {
    return Dataset(read_transactions(transactions));
}
Dataset DatasetLoader::load_labeled(const std::filesystem::path& transactions, const std::filesystem::path& labels) const {
    return Dataset(read_transactions(transactions), read_labels(labels));
}
Dataset DatasetLoader::load_sd(const InputPaths& paths) const {
    auto stream = open(paths.mapping);
    const auto mapping = nlohmann::json::parse(stream);
    std::unordered_map<ItemId, FeatureId> items;
    std::unordered_set<std::string> values;
    if (!mapping.at("items").is_array()) throw std::invalid_argument("Mapping items must be an array");
    for (const auto& entry : mapping.at("items")) {
        const auto id = unsigned_integer(entry.at("id"));
        const auto feature = unsigned_integer(entry.at("feature_index"));
        if (id == 0 || feature == 0 || id > std::numeric_limits<ItemId>::max() || feature > std::numeric_limits<FeatureId>::max())
            throw std::invalid_argument("Mapping ID out of range");
        if (!items.emplace(static_cast<ItemId>(id), static_cast<FeatureId>(feature)).second)
            throw std::invalid_argument("Duplicate mapping item");
        if (entry.contains("value")) {
            const auto key = std::to_string(feature) + ":" + entry.at("value").get<std::string>();
            if (!values.insert(key).second) throw std::invalid_argument("Duplicate mapped feature value");
        }
    }
    if (mapping.contains("target") && mapping.at("target").at("included_in_items").get<bool>())
        throw std::invalid_argument("Target must not be included in items");
    Dataset result(read_transactions(paths.transactions), read_labels(paths.labels), FeatureSchema(std::move(items)));
    const auto check = [&](const char* field, Count expected) {
        if (mapping.contains(field) && unsigned_integer(mapping.at(field)) != expected)
            throw std::invalid_argument(std::string("Mapping metadata mismatch: ") + field);
    };
    check("row_count", result.population().total);
    check("positive_count", result.population().positive);
    check("negative_count", result.population().total - result.population().positive);
    check("item_count", result.schema()->size());
    check("feature_count", result.schema()->feature_count());
    return result;
}
} // namespace patriciasd
