#ifndef ISLAND_HEX_TOKEN_H_
#define ISLAND_HEX_TOKEN_H_

#include <cstdint>
#include <random>
#include <string>

namespace island {

// 24 random hex digits: what a script Island runs in a page must send back.
[[nodiscard]] inline std::string RandomHexToken() {
    std::random_device device;
    std::mt19937_64 engine((static_cast<std::uint64_t>(device()) << 32U) ^ device());
    static constexpr char kHex[] = "0123456789abcdef";
    std::string token;
    for (int index = 0; index < 24; ++index) {
        token += kHex[engine() & 0xFU];
    }
    return token;
}

}  // namespace island

#endif  // ISLAND_HEX_TOKEN_H_
