#ifndef ISLAND_TAB_SOUND_H_
#define ISLAND_TAB_SOUND_H_

#include <cstdint>

namespace island {

// What a tab's row and rail icon show about sound.
enum class TabSoundIndicator : std::uint8_t { kNone, kPlaying, kMuted };

// Rounds without a playing element before the icon goes, so a short gap between two tracks does
// not blink it.
inline constexpr int kQuietRoundsBeforeSilent = 2;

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

    void OnAudible() noexcept {
        if (!audible_) {
            element_seen_ = false;
        }
        audible_ = true;
        quiet_rounds_ = 0;
    }

    // The answer of one round: whether any frame had a playing audio or video element.
    void OnRound(bool element_playing) noexcept {
        if (!audible_) {
            return;
        }
        if (element_playing) {
            element_seen_ = true;
            quiet_rounds_ = 0;
        } else if (element_seen_ && ++quiet_rounds_ >= kQuietRoundsBeforeSilent) {
            audible_ = false;
        }
    }

    // The main page changed. Chromium does not report sound that carries on across the change,
    // so the icon is not dropped here: the rounds that follow drop it if nothing plays.
    void OnNewDocument() noexcept { element_seen_ = true; }

    // The browser is gone (tab sleep).
    void Silence() noexcept { audible_ = false; }

  private:
    bool muted_ = false;
    bool audible_ = false;
    bool element_seen_ = false;
    int quiet_rounds_ = 0;
};

}  // namespace island

#endif  // ISLAND_TAB_SOUND_H_
