#ifndef ISLAND_MAIN_CERTIFICATE_POLICY_H_
#define ISLAND_MAIN_CERTIFICATE_POLICY_H_

#include "include/cef_request_context.h"

namespace island {

// Keeps certificate checks strict in one profile. Call once its context is initialized, before
// a browser uses it.
void ApplyCertificatePolicy(CefRefPtr<CefRequestContext> context);

}  // namespace island

#endif  // ISLAND_MAIN_CERTIFICATE_POLICY_H_
