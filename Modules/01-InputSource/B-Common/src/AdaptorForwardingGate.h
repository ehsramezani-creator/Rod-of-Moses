#pragma once
#include <cstdint>
#include <limits>
namespace inputsource {
class AdaptorForwardingGate final {
public:
    bool activate() noexcept { if (active_) return false; active_ = true; return true; }
    bool deactivate() noexcept { if (!active_) return false; active_ = false; return true; }
    bool isActive() const noexcept { return active_; }
    bool canStopSource() const noexcept { return !active_; }
    bool canChangeSource() const noexcept { return !active_; }
    template <typename Frame>
    void stampFrame(Frame& frame, std::uint64_t sequence) const noexcept {
        frame.sequence = sequence;
        frame.displayFrameNumber = sequence;
    }
    bool rollbackSequence(std::uint64_t sequence) noexcept {
        if (sequence_ == 0 || sequence_ != sequence) return false;
        --sequence_;
        return true;
    }
    bool nextSequence(std::uint64_t& output) noexcept {
        if (!active_ || sequence_ == std::numeric_limits<std::uint64_t>::max()) return false;
        output = ++sequence_;
        return true;
    }
    void resetSequence() noexcept { sequence_ = 0; }
    void stop() noexcept { active_ = false; sequence_ = 0; }
    std::uint64_t sequence() const noexcept { return sequence_; }
private:
    bool active_ = false;
    std::uint64_t sequence_ = 0;
};
} // namespace inputsource
