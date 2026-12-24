#include "certificate_policy.h"

#include <cstdio>

#include "include/cef_values.h"

namespace island {

void ApplyCertificatePolicy(CefRefPtr<CefRequestContext> context) {
    if (!context) {
        return;
    }
    const CefRefPtr<CefValue> off = CefValue::Create();
    off->SetBool(false);
    CefString error;
    if (!context->SetPreference("ssl.error_override_allowed", off, error)) {
        std::fprintf(stderr, "island: could not set the certificate preference: %s\n",
                     error.ToString().c_str());
    }
    // Exceptions a profile already holds would outlast the preference.
    context->ClearCertificateExceptions(nullptr);
    context->CloseAllConnections(nullptr);
}

}  // namespace island
