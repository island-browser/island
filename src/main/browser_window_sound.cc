// BrowserWindow's tab sound: which tabs play, and mute. The declarations live in browser_window.h
// and the per-tab state in tab_sound.h.
//
// CEF reports that a page became audible, never that it stopped: the stop callbacks fire only for
// captured audio, and capturing takes the sound from the speakers. So the window asks the page.

#include <string>
#include <string_view>
#include <vector>

#include "browser_window.h"
#include "hex_token.h"
#include "include/base/cef_callback.h"
#include "include/cef_browser.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"

namespace island {
namespace {

// "<prefix><token>:<playing 0|1>"
constexpr std::string_view kSoundAnswerPrefix = "\x01island-sound:";
constexpr int kSoundRoundMs = 1000;

// Run in every frame of an audible tab. The main frame always answers, so a busy page is not
// taken for a silent one; another frame answers only when an element in it plays.
std::string SoundQuestionScript(const std::string& token) {
    return R"JS((function () {
  var playing = 0;
  try {
    var media = document.querySelectorAll('audio,video');
    for (var i = 0; i < media.length && !playing; i++) {
      var m = media[i];
      if (!m.paused && !m.ended && !m.muted && m.volume > 0) playing = 1;
    }
  } catch (e) {}
  if (playing || window === window.top) console.log('\u0001island-sound:)JS" +
           token + R"JS(:' + playing);
})();)JS";
}

}  // namespace

void BrowserWindow::OnTabAudible(TabId id) {
    CEF_REQUIRE_UI_THREAD();
    Tab* tab = closing_ ? nullptr : FindTabById(id);
    if (tab == nullptr) {
        return;
    }
    const TabSoundIndicator before = tab->sound().indicator();
    tab->sound().OnAudible();
    if (tab->sound().indicator() != before) {
        UpdateChromeCollections();
    }
    if (tab->has_browser()) {  // nothing to ask without a page
        // At once: a notification sound is over before the first round. Only this tab, so the
        // open questions of others are not closed early.
        AskSound(*tab);
        ScheduleSoundRound();
    }
}

void BrowserWindow::AskSound(const Tab& tab) {
    const CefRefPtr<CefBrowser> browser = tab.browser();
    if (browser == nullptr) {
        return;
    }
    SoundQuestion& question = sound_questions_[tab.id().value];
    if (question.token.empty() || question.browser_id != browser->GetIdentifier()) {
        question = {.token = RandomHexToken(), .browser_id = browser->GetIdentifier()};
    }
    const std::string script = SoundQuestionScript(question.token);
    std::vector<CefString> frames;
    browser->GetFrameIdentifiers(frames);
    for (const CefString& identifier : frames) {
        if (const CefRefPtr<CefFrame> frame = browser->GetFrameByIdentifier(identifier)) {
            frame->ExecuteJavaScript(script, frame->GetURL(), 0);
        }
    }
}

bool BrowserWindow::HandleSoundMessage(CefRefPtr<CefBrowser> browser, const std::string& text) {
    CEF_REQUIRE_UI_THREAD();
    if (!text.starts_with(kSoundAnswerPrefix)) {
        return false;
    }
    const std::size_t end = text.find(':', kSoundAnswerPrefix.size());
    if (end == std::string::npos || browser == nullptr) {
        return true;
    }
    const std::string token =
        text.substr(kSoundAnswerPrefix.size(), end - kSoundAnswerPrefix.size());
    for (const auto& [id, question] : sound_questions_) {
        if (question.token == token && question.browser_id == browser->GetIdentifier()) {
            OnSoundAnswer(TabId{id}, text.substr(end + 1) == "1");
            break;
        }
    }
    return true;
}

void BrowserWindow::OnSoundAnswer(TabId id, bool playing) {
    CEF_REQUIRE_UI_THREAD();
    Tab* tab = closing_ ? nullptr : FindTabById(id);
    if (tab == nullptr) {
        return;
    }
    SoundQuestion& question = sound_questions_[id.value];
    question.answered = true;
    if (!playing) {
        return;
    }
    question.playing = true;
    const bool was_audible = tab->sound().audible();
    tab->sound().OnPlaying();
    if (!was_audible) {
        UpdateChromeCollections();
        ScheduleSoundRound();
    }
}

void BrowserWindow::StartSoundDocument(Tab& tab) {
    // Answers from the old page carry the old token and are dropped.
    sound_questions_.erase(tab.id().value);
    tab.sound().OnNewDocument();
    if (tab.sound().audible()) {
        ScheduleSoundRound();
    }
}

void BrowserWindow::ScheduleSoundRound() {
    if (sound_round_scheduled_ || closing_ || !ui_tasks_enabled_for_test_) {
        return;
    }
    sound_round_scheduled_ = true;
    CefPostDelayedTask(TID_UI,
                       CefCreateClosureTask(base::BindOnce(&BrowserWindow::RunSoundRound,
                                                           CefRefPtr<BrowserWindow>(this))),
                       kSoundRoundMs);
}

// Closes the last round and asks again.
void BrowserWindow::RunSoundRound() {
    CEF_REQUIRE_UI_THREAD();
    sound_round_scheduled_ = false;
    if (closing_) {
        return;
    }
    bool changed = false;
    for (auto it = sound_questions_.begin(); it != sound_questions_.end();) {
        Tab* tab = FindTabById(TabId{it->first});
        if (tab == nullptr) {
            it = sound_questions_.erase(it);
            continue;
        }
        if (it->second.answered && !it->second.playing && tab->sound().audible()) {
            tab->sound().OnQuietRound();
            changed = changed || !tab->sound().audible();
        }
        it->second.answered = false;
        it->second.playing = false;
        ++it;
    }
    bool again = false;
    const auto ask = [&](const Tab& tab) {
        if (tab.sound().ShouldAsk() && tab.has_browser()) {
            again = true;
            AskSound(tab);
        }
    };
    for (const Space& space : spaces_) {
        for (const Tab& tab : space.tabs()) {
            ask(tab);
        }
    }
    for (const auto& [key, tab] : virtual_tabs_) {
        ask(tab);
    }
    if (changed) {
        UpdateChromeCollections();
    }
    if (again) {
        ScheduleSoundRound();
    }
}

void BrowserWindow::SetTabMuted(TabId id, bool muted) {
    CEF_REQUIRE_UI_THREAD();
    Tab* tab = closing_ ? nullptr : FindTabById(id);
    if (tab == nullptr || tab->sound().muted() == muted) {
        return;
    }
    tab->sound().SetMuted(muted);
    if (const CefRefPtr<CefBrowser> browser = tab->browser()) {
        browser->GetHost()->SetAudioMuted(muted);
    }
    UpdateChromeCollections();
}

void BrowserWindow::ToggleTabSoundMuted(std::size_t index) {
    const Space& space = active_space();
    if (index < space.tab_count()) {
        const Tab& tab = space.tabs()[index];
        SetTabMuted(tab.id(), !tab.sound().muted());
    }
}

// Favorites are left alone: their rows show no mark, so a muted one would be silent with no
// visible reason.
void BrowserWindow::MuteOtherTabs() {
    CEF_REQUIRE_UI_THREAD();
    const Tab* shown = ShownTab();
    std::vector<TabId> others;
    for (const Space& space : spaces_) {
        for (const Tab& tab : space.tabs()) {
            if (&tab != shown && tab.sound().audible()) {
                others.push_back(tab.id());
            }
        }
    }
    for (const TabId id : others) {
        SetTabMuted(id, true);
    }
}

}  // namespace island
