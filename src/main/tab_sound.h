#ifndef ISLAND_TAB_SOUND_H_
#define ISLAND_TAB_SOUND_H_

#include <cstdint>

namespace island {

// What a tab's row and rail icon show about sound.
enum class TabSoundIndicator : std::uint8_t { kNone, kPlaying, kMuted };

// Rounds without a playing element before the icon goes, so a short gap between two tracks does
// not blink it.
inline constexpr int kQuietRoundsBeforeSilent = 2;
inline constexpr int kRoundsLookingForElement = 10;

// One tab's sound. CEF says only that a page became audible, never that it stopped, so the window
// asks the page in rounds while audible() holds. Sound that no audio or video element accounts for
// (a script) cannot be followed; it counts until the main page changes. The mute is the person's
// choice and lives as long as the tab.
class TabSound {
  public:
    [[nodiscard]] bool muted() const noexcept { return muted_; }
    void SetMuted(bool muted) noexcept { muted_ = muted; }
    [[nodiscard]] bool audible() const noexcept { return audible_; }

    [[nodiscard]] TabSoundIndicator indicator() const noexcept {
        if (muted_) {
            return TabSoundIndicator::kMuted;
        }
        return audible_ ? TabSoundIndicator::kPlaying : TabSoundIndicator::kNone;
    }

    // Whether another round is worth asking: sound that no element has accounted for after
    // kRoundsLookingForElement answers has nothing to be followed by.
    [[nodiscard]] bool ShouldAsk() const noexcept {
        return audible_ && (element_seen_ || unseen_rounds_ < kRoundsLookingForElement);
    }

    void OnAudible() noexcept {
        audible_ = true;
        element_seen_ = false;
        quiet_rounds_ = 0;
        unseen_rounds_ = 0;
    }

    // A frame found a playing element. It may answer late, after the icon went: a busy page.
    void OnPlaying() noexcept {
        audible_ = true;
        element_seen_ = true;
        quiet_rounds_ = 0;
    }

    // A round in which the main frame answered and no frame found a playing element. A round
    // with no answer says nothing.
    void OnQuietRound() noexcept {
        if (!audible_) {
            return;
        }
        if (!element_seen_) {
            ++unseen_rounds_;
        } else if (++quiet_rounds_ >= kQuietRoundsBeforeSilent) {
            audible_ = false;
        }
    }

    // The main page changed. Chromium does not report sound that carries on across the change,
    // so the icon is not dropped here: the rounds that follow drop it if nothing plays.
    void OnNewDocument() noexcept {
        element_seen_ = true;
        quiet_rounds_ = 0;
    }

    // The browser is gone (tab sleep).
    void Silence() noexcept { audible_ = false; }

  private:
    bool muted_ = false;
    bool audible_ = false;
    bool element_seen_ = false;
    int quiet_rounds_ = 0;
    int unseen_rounds_ = 0;
};

}  // namespace island

#endif  // ISLAND_TAB_SOUND_H_
