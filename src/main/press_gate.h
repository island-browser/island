#ifndef ISLAND_MAIN_PRESS_GATE_H_
#define ISLAND_MAIN_PRESS_GATE_H_

#include <chrono>

namespace island {

// Lets a press through only after a pause since the card appeared or since the last ignored press,
// so a double click meant for something else cannot answer it.
class PressGate {
  public:
    static constexpr std::chrono::milliseconds kDelay{500};

    void Start(std::chrono::steady_clock::time_point now) noexcept { since_ = now; }
    [[nodiscard]] bool Press(std::chrono::steady_clock::time_point now) noexcept {
        const bool counts = now - since_ >= kDelay;
        since_ = now;
        return counts;
    }

  private:
    std::chrono::steady_clock::time_point since_;
};

// A key event that only holds Cmd+Q down. Its first repeat comes later than the delay above, so
// without this, holding the keys would confirm the question that the first press raised.
// `character` is what the key types with Cmd held, which is Latin on other layouts too.
[[nodiscard]] constexpr bool IsHeldQuit(bool repeat, bool command, char32_t character) noexcept {
    return repeat && command && (character == U'q' || character == U'Q');
}

// A repeat of anything that can be a shortcut: a key with a modifier, or a function key. "Close
// tab" can be given other keys, so while the card is up none of these may count again.
[[nodiscard]] constexpr bool IsHeldShortcut(bool repeat, bool modifier,
                                            char32_t character) noexcept {
    constexpr char32_t kF1 = 0xF704;  // AppKit's characters for F1 to F35
    constexpr char32_t kF35 = 0xF726;
    return repeat && (modifier || (character >= kF1 && character <= kF35));
}

// New Tab, Close Tab and Quit go to the menu before the page, as in Chrome: the page's view would
// otherwise hold them until the page answers, and a hung page never does.
[[nodiscard]] constexpr bool IsReservedShortcut(bool command_only, char32_t character) noexcept {
    return command_only && (character == U't' || character == U'T' || character == U'w' ||
                            character == U'W' || character == U'q' || character == U'Q');
}

}  // namespace island

#endif  // ISLAND_MAIN_PRESS_GATE_H_
