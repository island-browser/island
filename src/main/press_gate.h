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

// The same for Cmd+W while the card asks about closing a tab.
[[nodiscard]] constexpr bool IsHeldCloseTab(bool repeat, bool command,
                                            char32_t character) noexcept {
    return repeat && command && (character == U'w' || character == U'W');
}

}  // namespace island

#endif  // ISLAND_MAIN_PRESS_GATE_H_
