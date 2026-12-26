#include "web_color_scheme.h"

namespace island {

void ApplyGlobalWebColorScheme(cef_color_variant_t scheme) {
    CefRefPtr<CefRequestContext> context = CefRequestContext::GetGlobalContext();
    // The check keeps a color-mode notification that re-enters the theme path from calling back
    // into the context.
    if (context && context->GetChromeColorSchemeMode() != scheme) {
        context->SetChromeColorScheme(scheme, 0);
    }
}

}  // namespace island
