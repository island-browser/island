#include "web_color_scheme.h"

#include <gtest/gtest.h>

namespace island {
namespace {

TEST(WebColorScheme, GlobalContextFollowsTheTheme) {
    for (const cef_color_variant_t scheme :
         {CEF_COLOR_VARIANT_LIGHT, CEF_COLOR_VARIANT_DARK, CEF_COLOR_VARIANT_SYSTEM}) {
        ApplyGlobalWebColorScheme(scheme);
        EXPECT_EQ(CefRequestContext::GetGlobalContext()->GetChromeColorSchemeMode(), scheme);
    }
}

}  // namespace
}  // namespace island
