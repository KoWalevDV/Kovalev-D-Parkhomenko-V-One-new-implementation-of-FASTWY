#include "patriciasd/subgroup.hpp"
#include <algorithm>
#include <limits>
#include <ostream>
#include <nlohmann/json.hpp>
namespace patriciasd {
namespace {
Count multiply(Count a, Count b) {
 if (a && b > std::numeric_limits<Count>::max()/a) throw std::overflow_error("WRAcc product overflow");
 return a*b;
}
}
Wracc::Wracc(Population population):population_(population),denominator_(0) {
 population.validate(); if (!population.total) throw std::invalid_argument("Empty WRAcc population");
 denominator_=multiply(population.total,population.total);
}
std::int64_t Wracc::numerator(Counts c) const {
 c.validate();if(c.total>population_.total || c.positive>population_.positive || c.total-c.positive>population_.total-population_.positive) throw std::invalid_argument("Invalid subgroup coverage");
 const auto a=multiply(c.positive,population_.total), b=multiply(c.total,population_.positive);
 const auto magnitude=a>=b?a-b:b-a;
 constexpr auto maximum=static_cast<Count>(std::numeric_limits<std::int64_t>::max());
 if(magnitude>maximum+(a<b?Count{1}:Count{0})) throw std::overflow_error("WRAcc numerator overflow");
 if(a<b && magnitude==maximum+1) return std::numeric_limits<std::int64_t>::min();
 return a>=b?static_cast<std::int64_t>(magnitude):-static_cast<std::int64_t>(magnitude);
}
double Wracc::value(std::int64_t n) const { return static_cast<double>(n)/static_cast<double>(denominator_); }
bool BetterSubgroup::operator()(const Subgroup&a,const Subgroup&b) const {
 if(a.numerator!=b.numerator)return a.numerator>b.numerator;
 if(a.support.total!=b.support.total)return a.support.total>b.support.total;
 if(a.items.size()!=b.items.size())return a.items.size()<b.items.size();
 return a.items<b.items;
}
TopKCollector::TopKCollector(Population p,std::optional<std::size_t> k):quality_(p),limit_(k){if(k && !*k)throw std::invalid_argument("top_k must be positive");}
void TopKCollector::accept(std::span<const ItemId> items,Counts c){
 if(items.empty() || !c.total)throw std::invalid_argument("Empty subgroup");
 Subgroup candidate{{items.begin(),items.end()},c,quality_.numerator(c)};
 std::sort(candidate.items.begin(),candidate.items.end());
 if(std::adjacent_find(candidate.items.begin(),candidate.items.end())!=candidate.items.end())throw std::invalid_argument("Duplicate description item");
 if(!limit_ || heap_.size()<*limit_)heap_.push(std::move(candidate));
 else if(BetterSubgroup{}(candidate,heap_.top())){heap_.pop();heap_.push(std::move(candidate));}
}
std::vector<Subgroup> TopKCollector::results() const {auto copy=heap_;std::vector<Subgroup> out;while(!copy.empty()){out.push_back(copy.top());copy.pop();}std::sort(out.begin(),out.end(),BetterSubgroup{});return out;}
SubgroupResult SubgroupDiscovery::run(ConditionalView root,Population p,const FeatureSchema& schema,const SubgroupOptions& o) const {
 if(root.coverage()!=p)throw std::invalid_argument("SD root must cover original population");
 for(Rank r=0;r<root.trie().order().size();++r)(void)schema.feature(root.trie().order().external(r));
 TopKCollector collector(p,o.top_k);DescriptionPolicy policy(schema,o.max_depth);
 auto stats=DfsMiner(o.direct,o.projection).run(root,o.min_support,collector,&policy);
 return {p,o,std::move(stats),collector.results()};
}
void write_subgroups(std::ostream& stream,const SubgroupResult& r){
 using nlohmann::json;Wracc quality(r.population);json results=json::array();
 for(const auto& s:r.results)results.push_back({{"items",s.items},{"support",s.support.total},{"positiveSupport",s.support.positive},{"wracc",quality.value(s.numerator)},{"wraccNumerator",std::to_string(s.numerator)},{"meetsMinSup",true},{"meetsMaxDepth",true}});
 json out={{"schema_version",1},{"implementation","PatriciaSD C++20"},{"population",{{"N",r.population.total},{"P",r.population.positive}}},{"parameters",{{"min_sup",r.options.min_support},{"max_depth",r.options.max_depth},{"top_k",r.options.top_k?json(*r.options.top_k):json(nullptr)},{"include_empty",false}}},{"ranking","WRAcc descending (exact numerator), support descending, depth ascending, numeric item tuple ascending"},{"wracc_denominator",std::to_string(quality.denominator())},{"stats",{{"frequent",r.stats.emitted},{"direct_batches",r.stats.direct_batches},{"direct_generated",r.stats.direct_generated},{"bulk_direct_batches",r.stats.bulk_direct_batches},{"physical_projections",r.stats.physical_projections},{"max_projection_depth",r.stats.max_projection_depth}}},{"results",results}};
 stream<<out.dump(2)<<'\n';if(!stream)throw std::runtime_error("Error writing SD JSON");
}
}
