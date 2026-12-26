#pragma once

#include <string>

#include "include/views/cef_textfield.h"

namespace island {

// CefTextfield::SetText() ignores an empty string, so clearing a field deletes its selection
// instead. A read-only field refuses that, so it is made writable for the moment.
inline void SetTextfieldText(const CefRefPtr<CefTextfield>& field, const std::string& text) {
    if (!text.empty()) {
        field->SetText(text);
        return;
    }
    const bool read_only = field->IsReadOnly();
    field->SetReadOnly(false);
    field->SelectAll(/*reversed=*/false);
    field->ExecuteCommand(CEF_TFC_DELETE);
    // Undo must not bring the old text back.
    field->ClearEditHistory();
    field->SetReadOnly(read_only);
}

}  // namespace island
