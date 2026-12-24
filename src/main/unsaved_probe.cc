#include "unsaved_probe.h"

namespace island {

namespace {

constexpr std::string_view kScript = R"JS((function () {
  if (navigator.userActivation && !navigator.userActivation.hasBeenActive) return false;
  var event = document.createEvent('BeforeUnloadEvent');
  event.initEvent('beforeunload', false, true);
  window.dispatchEvent(event);
  return Boolean(event.defaultPrevented || event.returnValue);
})())JS";

}  // namespace

json::Value UnsavedProbeParams() {
    return json::Value::MakeObject()
        .Set("expression", json::Value::String(std::string(kScript)))
        .Set("returnByValue", json::Value::Bool(true));
}

bool SaysUnsaved(const json::Value& result) {
    const json::Value* remote = result.FindMember("result");
    return remote != nullptr && remote->BoolOr("value", false);
}

}  // namespace island
