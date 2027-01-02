#include "address_list.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace island {
namespace {

TEST(AddressListTest, GivenTwoAddressesOnSeparateLinesWhenParsedThenTheyAreAListInOrder) {
    const AddressList list = ParseAddressList("https://a.test/\nhttp://b.test/x?y=1\n");
    EXPECT_EQ(list.kind, AddressListKind::kList);
    EXPECT_EQ(list.urls, (std::vector<std::string>{"https://a.test/", "http://b.test/x?y=1"}));
}

TEST(AddressListTest, GivenBlankLinesAndCrlfWhenParsedThenTheyAreSkipped) {
    const AddressList list =
        ParseAddressList("\r\n  https://a.test/  \r\n\r\n\t\nHTTPS://b.test\r\n");
    EXPECT_EQ(list.kind, AddressListKind::kList);
    EXPECT_EQ(list.urls, (std::vector<std::string>{"https://a.test/", "HTTPS://b.test"}));
}

TEST(AddressListTest, GivenASingleAddressWhenParsedThenItIsNotAList) {
    EXPECT_EQ(ParseAddressList("https://a.test/").kind, AddressListKind::kNotAList);
    EXPECT_EQ(ParseAddressList("https://a.test/\n\n").kind, AddressListKind::kNotAList);
}

TEST(AddressListTest, GivenTextAmongTheAddressesWhenParsedThenItIsNotAList) {
    EXPECT_EQ(ParseAddressList("https://a.test/\nhello\nhttps://b.test/").kind,
              AddressListKind::kNotAList);
    EXPECT_EQ(ParseAddressList("https://a.test/\nhttps://b.test/ extra").kind,
              AddressListKind::kNotAList);
    EXPECT_EQ(ParseAddressList("https://a.test/\nftp://b.test/").kind, AddressListKind::kNotAList);
    EXPECT_EQ(ParseAddressList("https://a.test/\nexample.test").kind, AddressListKind::kNotAList);
}

TEST(AddressListTest, GivenBareSchemesWhenParsedThenTheyAreNotAddresses) {
    EXPECT_EQ(ParseAddressList("https://\nhttp://a.test/").kind, AddressListKind::kNotAList);
    EXPECT_EQ(ParseAddressList("https:///\nhttp://a.test/").kind, AddressListKind::kNotAList);
    EXPECT_EQ(ParseAddressList("https://?x\nhttp://a.test/").kind, AddressListKind::kNotAList);
    EXPECT_EQ(ParseAddressList("https://a\nhttp://a.test/").kind, AddressListKind::kList);
    EXPECT_EQ(ParseAddressList("httpx://a.test/\nhttp://a.test/").kind, AddressListKind::kNotAList);
}

TEST(AddressListTest, GivenEmptyTextWhenParsedThenItIsNotAList) {
    EXPECT_EQ(ParseAddressList("").kind, AddressListKind::kNotAList);
    EXPECT_EQ(ParseAddressList(" \n \n").kind, AddressListKind::kNotAList);
}

TEST(AddressListTest, GivenThirtyAddressesWhenParsedThenTheyAreAList) {
    std::string text;
    for (std::size_t index = 0; index < kMaxAddressListLength; ++index) {
        text += "https://a.test/" + std::to_string(index) + "\n";
    }
    const AddressList list = ParseAddressList(text);
    EXPECT_EQ(list.kind, AddressListKind::kList);
    EXPECT_EQ(list.urls.size(), kMaxAddressListLength);
}

TEST(AddressListTest, GivenMoreThanFiveAddressesWhenPlannedThenItAsksFirst) {
    EXPECT_FALSE(AddressListNeedsConfirmation(1));
    EXPECT_FALSE(AddressListNeedsConfirmation(kAddressListConfirmAbove));
    EXPECT_TRUE(AddressListNeedsConfirmation(kAddressListConfirmAbove + 1));
}

TEST(AddressListTest, GivenMoreThanTheLimitWhenParsedThenItIsTooLong) {
    std::string text;
    for (std::size_t index = 0; index <= kMaxAddressListLength; ++index) {
        text += "https://a.test/" + std::to_string(index) + "\n";
    }
    const AddressList list = ParseAddressList(text);
    EXPECT_EQ(list.kind, AddressListKind::kTooLong);
    EXPECT_TRUE(list.urls.empty());
}

}  // namespace
}  // namespace island
