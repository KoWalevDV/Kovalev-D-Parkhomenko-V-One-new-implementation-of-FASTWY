#pragma once
#include "dataset.hpp"
namespace patriciasd {
class DescriptionPolicy {
public:
 explicit DescriptionPolicy(const FeatureSchema& schema, std::size_t max_depth) : schema_(&schema), depth_(max_depth) {}
 bool allows(std::span<const ItemId> prefix, ItemId item) const {
  if (prefix.size() >= depth_) return false;
  const auto feature = schema_->feature(item);
  for (auto old : prefix) if (schema_->feature(old) == feature) return false;
  return true;
 }
 std::size_t max_depth() const noexcept { return depth_; }
private:
 const FeatureSchema* schema_; std::size_t depth_;
};
}
