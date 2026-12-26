#include "unsaved_probe.h"

namespace island {

namespace {

// Frames of other origins throw and are skipped; their same-origin children are still reached.
constexpr std::string_view kScript = R"JS((function ask(view) {
  try {
    var activation = view.navigator.userActivation;
    if (!activation || activation.hasBeenActive) {
      var event = view.document.createEvent('BeforeUnloadEvent');
      event.initEvent('beforeunload', false, true);
      view.dispatchEvent(event);
      if (event.defaultPrevented || event.returnValue) return true;
    }
  } catch (e) {}
  for (var i = 0; i < view.frames.length; i++) {
    if (ask(view.frames[i])) return true;
  }
  return false;
})(window))JS";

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
