#pragma once
#include <string>
#include <string_view>

namespace phx {
std::string sha256_hex(std::string_view data);  // 64 lowercase hex digits
}  // namespace phx
