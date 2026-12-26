#pragma once

#include <algorithm>

namespace absl {
template <typename Container, typename Value>
void c_fill(Container& container, const Value& value) {
    std::fill(container.begin(), container.end(), value);
}
}  // namespace absl
