#pragma once
#include "miner.hpp"
#include <queue>
namespace patriciasd {
class Wracc {
public:
 explicit Wracc(Population population);
 std::int64_t numerator(Counts subgroup) const;
 Count denominator() const noexcept { return denominator_; }
 double value(std::int64_t numerator) const;
 Population population() const noexcept { return population_; }
private: Population population_; Count denominator_;
};
struct Subgroup { std::vector<ItemId> items; Counts support; std::int64_t numerator; };
struct BetterSubgroup { bool operator()(const Subgroup& a, const Subgroup& b) const; };
class TopKCollector final : public CandidateSink {
public:
 TopKCollector(Population population, std::optional<std::size_t> top_k);
 void accept(std::span<const ItemId>, Counts) override;
 std::vector<Subgroup> results() const;
 std::size_t retained() const noexcept { return heap_.size(); }
private: Wracc quality_; std::optional<std::size_t> limit_;
 std::priority_queue<Subgroup,std::vector<Subgroup>,BetterSubgroup> heap_;
};
struct SubgroupOptions {
 Count min_support=1; std::size_t max_depth=1; std::optional<std::size_t> top_k;
 DirectMode direct=DirectMode::On; ProjectionPolicy projection=ProjectionPolicy::Never;
};
struct SubgroupResult { Population population; SubgroupOptions options; MiningStats stats; std::vector<Subgroup> results; };
class SubgroupDiscovery {
public:
 SubgroupResult run(ConditionalView root, Population population, const FeatureSchema& schema, const SubgroupOptions& options) const;
};
void write_subgroups(std::ostream&, const SubgroupResult&);
int run_sd_cli(int argc, char** argv);
}
