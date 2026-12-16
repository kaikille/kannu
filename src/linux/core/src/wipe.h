#pragma once

#include <cstddef>

namespace kannu {

// Zeroes a secret in a way the compiler does not drop as a store nobody reads.
void wipe(void* data, std::size_t size);

}  // namespace kannu
