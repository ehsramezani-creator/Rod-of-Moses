#pragma once

#include "Adaptor/InputFrameInfo.h"
#include "StandardFrame.h"
#include "FrameSource.h"

#include <QString>

#include <chrono>

namespace adaptor
{

// Accepts standardized frames and exposes the latest frame plus its metadata.
// It does not capture images, depend on a specific source, or contain GUI code.
class InputFrameAdapter final
{
public:
    InputFrameAdapter() = default;

    // Returns false and leaves the previous state unchanged for invalid frames.
    bool submitFrame(
        const framecore::StandardFrame& frame,
        const framecore::SourceDescriptor& sourceDescriptor,
        const QString& sourceLabel,
        bool sourceConnected);

    // Compatibility overload for callers that only have a display label.
    bool submitFrame(
        const framecore::StandardFrame& frame,
        const QString& sourceLabel,
        bool sourceConnected);

    // Returns nullptr when no valid frame has been accepted.
    const framecore::StandardFrame* latestFrame() const noexcept;

    bool hasFrame() const noexcept;
    const InputFrameInfo& latestInfo() const noexcept;
    const framecore::SourceDescriptor& latestSourceDescriptor() const noexcept;

    // Clears the current frame and resets capture timing state.
    void clear() noexcept;

private:
    framecore::StandardFrame latestFrame_;
    InputFrameInfo latestInfo_;
    framecore::SourceDescriptor latestSourceDescriptor_;
    std::chrono::steady_clock::time_point previousCaptureTime_{};
};

} // namespace adaptor
