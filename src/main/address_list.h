#ifndef ISLAND_ADDRESS_LIST_H_
#define ISLAND_ADDRESS_LIST_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace island {

// The most addresses one paste may open.
inline constexpr std::size_t kMaxAddressListLength = 30;

enum class AddressListKind : std::uint8_t {
    // Not a list: the text is handled as it was before (one address or a search).
    kNotAList,
    // Two or more addresses, one per line, each an http or https address.
    kList,
    // A list longer than kMaxAddressListLength; nothing should be opened.
    kTooLong,
};

// Opening more addresses than this asks first, with a palette card.
inline constexpr std::size_t kAddressListConfirmAbove = 5;

// Command ids of that card's two rows.
inline constexpr std::string_view kAddressListOpenCommand = "address_list:open";
inline constexpr std::string_view kAddressListCancelCommand = "address_list:cancel";

[[nodiscard]] constexpr bool AddressListNeedsConfirmation(std::size_t count) noexcept {
    return count > kAddressListConfirmAbove;
}

struct AddressList {
    AddressListKind kind = AddressListKind::kNotAList;
    // The addresses in order, only when kind is kList.
    std::vector<std::string> urls;

    bool operator==(const AddressList&) const = default;
};

// Reads pasted text as a list of addresses. The text is a list only when every
// non-empty line, with edge whitespace trimmed, is by itself an http or https
// address without inner whitespace, and there are at least two of them. Blank
// lines are skipped. Any other text, including a single address, is kNotAList.
[[nodiscard]] AddressList ParseAddressList(std::string_view text);

}  // namespace island

#endif  // ISLAND_ADDRESS_LIST_H_
