#include <gtest/gtest.h>

#include "certificate_policy.h"

namespace island {
namespace {

TEST(CertificatePolicy, TurnsTheOverrideOff) {
    const CefRefPtr<CefRequestContext> context = CefRequestContext::GetGlobalContext();
    ApplyCertificatePolicy(context);
    const CefRefPtr<CefValue> value = context->GetPreference("ssl.error_override_allowed");
    ASSERT_TRUE(value);
    EXPECT_FALSE(value->GetBool());
}

}  // namespace
}  // namespace island
