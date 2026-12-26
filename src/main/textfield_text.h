#pragma once

#include <string>

#include "include/views/cef_textfield.h"

namespace island {

// CefTextfield::SetText() ignores an empty string, so clearing a field deletes its selection
// instead. The field must not be read-only at the time.
inline void SetTextfieldText(const CefRefPtr<CefTextfield>& field, const std::string& text) {
    if (!text.empty()) {
        field->SetText(text);
        return;
    }
    field->SelectAll(/*reversed=*/false);
    field->ExecuteCommand(CEF_TFC_DELETE);
    // Undo must not bring the old text back.
    field->ClearEditHistory();
}

}  // namespace island
