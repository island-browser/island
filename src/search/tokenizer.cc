#include "search/tokenizer.h"

#include <cstdint>

namespace island {
namespace search {
namespace {

// The lowercase of a code point for the scripts listed in the header. Every result takes as many
// UTF-8 bytes as its input, so U+0130 and other letters that would not are left alone.
constexpr std::uint32_t FoldCodePoint(std::uint32_t c) {
    const auto within = [c](std::uint32_t first, std::uint32_t last) {
        return c >= first && c <= last;
    };
    // Russian is mostly typed without the dots of U+0451, so it and its capital match U+0435.
    if (c == 0x0401 || c == 0x0451) {
        return 0x0435;
    }
    // Blocks where capitals and small letters alternate, the capital on the even or odd number.
    if (within(0x0100, 0x012F) || within(0x0132, 0x0137) || within(0x014A, 0x0177) ||
        within(0x0460, 0x0481) || within(0x048A, 0x04BF) || within(0x04D0, 0x052F) ||
        within(0x1E00, 0x1E95) || within(0x1EA0, 0x1EFF)) {
        return (c % 2 == 0) ? c + 1 : c;
    }
    if (within(0x0139, 0x0148) || within(0x0179, 0x017E) || within(0x04C1, 0x04CE)) {
        return (c % 2 == 1) ? c + 1 : c;
    }
    if (within('A', 'Z') || (within(0x00C0, 0x00DE) && c != 0x00D7) || within(0x0391, 0x03A1) ||
        within(0x03A3, 0x03AB) || within(0x0410, 0x042F)) {
        return c + 32;
    }
    if (within(0x0400, 0x040F)) {
        return c + 80;  // the letters outside the basic range
    }
    if (within(0x0531, 0x0556)) {
        return c + 48;
    }
    if (within(0x0388, 0x038A)) {
        return c + 37;
    }
    switch (c) {
        case 0x0178:
            return 0x00FF;
        case 0x0386:
            return 0x03AC;
        case 0x038C:
            return 0x03CC;
        case 0x038E:
        case 0x038F:
            return c + 63;
        case 0x03C2:  // final sigma is the same letter as sigma
            return 0x03C3;
        case 0x04C0:
            return 0x04CF;
        default:
            return c;
    }
}

// True for bytes that are part of a token: ASCII alphanumerics and every byte
// with the high bit set (valid UTF-8 continuation/multibyte lead, or an
// opaque malformed byte). Everything else (ASCII whitespace/punctuation) is a
// delimiter.
constexpr bool IsTokenByte(char c) {
    const std::uint8_t u = static_cast<std::uint8_t>(c);
    const bool is_ascii_alnum =
        (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9');
    return is_ascii_alnum || u >= 0x80u;
}

void AppendTruncatedTo(std::string* out, std::string_view token) {
    if (token.size() <= kMaxTokenLength) {
        *out = token;
    } else {
        *out = token.substr(0, kMaxTokenLength);
    }
}

}  // namespace

std::size_t FoldCharacter(std::string_view text, std::size_t position,
                          std::array<char, 3>& out) noexcept {
    const auto byte = [&](std::size_t offset) {
        return static_cast<std::uint32_t>(static_cast<std::uint8_t>(text[position + offset]));
    };
    const auto continues = [&](std::size_t offset) {
        return position + offset < text.size() && (byte(offset) & 0xC0U) == 0x80U;
    };
    const std::uint32_t lead = byte(0);
    if (lead < 0x80U) {
        out[0] = static_cast<char>(FoldCodePoint(lead));
        return 1;
    }
    if (lead >= 0xC2U && lead <= 0xDFU && continues(1)) {
        const std::uint32_t folded = FoldCodePoint(((lead & 0x1FU) << 6) | (byte(1) & 0x3FU));
        out[0] = static_cast<char>(0xC0U | (folded >> 6));
        out[1] = static_cast<char>(0x80U | (folded & 0x3FU));
        return 2;
    }
    if (lead >= 0xE1U && lead <= 0xEFU && continues(1) && continues(2)) {
        const std::uint32_t folded =
            FoldCodePoint(((lead & 0x0FU) << 12) | ((byte(1) & 0x3FU) << 6) | (byte(2) & 0x3FU));
        out[0] = static_cast<char>(0xE0U | (folded >> 12));
        out[1] = static_cast<char>(0x80U | ((folded >> 6) & 0x3FU));
        out[2] = static_cast<char>(0x80U | (folded & 0x3FU));
        return 3;
    }
    out[0] = text[position];
    return 1;
}

std::string FoldCase(std::string_view text) {
    std::string folded;
    folded.reserve(text.size());
    std::array<char, 3> character{};
    for (std::size_t position = 0; position < text.size();) {
        const std::size_t length = FoldCharacter(text, position, character);
        folded.append(character.data(), length);
        position += length;
    }
    return folded;
}

std::vector<std::string> Tokenize(std::string_view input) {
    std::vector<std::string> tokens;
    std::string current;
    current.reserve(kMaxTokenLength);

    std::array<char, 3> character{};
    for (std::size_t position = 0; position < input.size();) {
        const std::size_t length = FoldCharacter(input, position, character);
        if (IsTokenByte(input[position])) {
            // Byte by byte: the cap is in bytes, as before.
            for (std::size_t index = 0; index < length && current.size() < kMaxTokenLength;
                 ++index) {
                current.push_back(character[index]);
            }
        } else if (!current.empty()) {
            tokens.push_back(std::move(current));
            current.clear();
        }
        position += length;
    }
    if (!current.empty()) {
        tokens.push_back(std::move(current));
    }
    return tokens;
}

std::string NormalizeToken(std::string_view token) {
    std::string out;
    AppendTruncatedTo(&out, FoldCase(token));
    return out;
}

}  // namespace search
}  // namespace island
