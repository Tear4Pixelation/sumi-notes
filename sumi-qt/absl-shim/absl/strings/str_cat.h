#pragma once

// Stand-in for the one piece of abseil material-color-utilities' C++ port uses in the code Sumi builds:
//  utils.cc's HexFromArgb(), `absl::StrCat(absl::Hex(argb))`.  It is on the include path of the
//  materialcolor target only (sumi-qt/CMakeLists.txt), so no platform needs abseil.  Same output as
//  abseil's: lowercase hex, no padding, no prefix.  If the library starts using more of abseil, the
//  build fails here rather than silently differing.

#include <cstdint>
#include <cstdio>
#include <string>

namespace absl {

struct Hex
{
  explicit Hex(uint32_t value) : value(value) {}
  uint32_t value;
};

inline std::string StrCat(const Hex& hex)
{
  char digits[9];
  std::snprintf(digits, sizeof(digits), "%x", static_cast<unsigned int>(hex.value));
  return digits;
}

}  // namespace absl
