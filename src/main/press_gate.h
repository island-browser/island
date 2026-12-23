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

}  // namespace island

#endif  // ISLAND_MAIN_PRESS_GATE_H_
