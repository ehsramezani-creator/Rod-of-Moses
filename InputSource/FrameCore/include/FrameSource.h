#pragma once

#include <opencv2/core/mat.hpp>

#include <chrono>
#include <string>

namespace framecore
{

enum class SourceKind
{
    Unknown,
    Camera,
    ScreenCapture,
    RecordedFile,
    NetworkStream
};

enum class ConnectionKind
{
    Unknown,
    USB,
    WiFi,
    Network,
    VirtualDevice,
    LocalDevice,
    File
};

// Describes a source independently of its brand or transport.
//
// sourceId must be supplied by a provider that can identify the source. It
// must remain empty when only a transient index is available; an OpenCV
// camera index is not a stable physical-device identifier.
struct SourceDescriptor
{
    std::string sourceId;
    std::string displayName;
    SourceKind sourceKind = SourceKind::Unknown;
    ConnectionKind connectionKind = ConnectionKind::Unknown;
    std::string backendId;
    // Provider-reported nominal capability; zero means unknown. Not measured arrival FPS.
    double nominalFps = 0.0;
    bool available = true;
    bool identityStable = false;
};

// Image returned by a source before standardization.
// The source must provide an owned or otherwise valid cv::Mat until read() returns.
struct RawFrame
{
    cv::Mat image;
    std::chrono::steady_clock::time_point capturedAt{
        std::chrono::steady_clock::now()
    };
};

// All capture modules implement this interface. Implementations can wrap
// Direct capture, recorded video, a webcam, or another future image source.
class IFrameSource
{
public:
    virtual ~IFrameSource() = default;

    IFrameSource() = default;
    IFrameSource(const IFrameSource&) = delete;
    IFrameSource& operator=(const IFrameSource&) = delete;

    virtual bool open() = 0;
    virtual bool read(RawFrame& frame) = 0;
    virtual bool isOpened() const = 0;
    virtual void close() noexcept = 0;
    virtual std::string name() const = 0;

    // Existing sources remain source-compatible. A concrete provider should
    // override this when it can report richer identity and connection data.
    virtual SourceDescriptor descriptor() const
    {
        SourceDescriptor result;
        result.displayName = name();
        return result;
    }
};

} // namespace framecore
