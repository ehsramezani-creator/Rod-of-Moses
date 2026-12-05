#pragma once

#include <opencv2/core/mat.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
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
    // Worker source generation and parent pipeline session identity. These are
    // distinct from the stable physical/source identifier above.
    std::optional<std::uint64_t> sourceGeneration;
    std::string sourceSessionId;
};

// Per-frame source geometry. The revision changes whenever the source-space
// dimensions or the mapping to desktop coordinates changes. Pixel-edge
// coordinates use a top-left origin, +X right, +Y down.
enum class SourceGeometrySpace : std::uint8_t
{
    SourceFramePixels,
    CameraSensorPixels,
    ClientPixels,
    WindowPixels,
    RectifiedFramePixels
};

// User-supplied four-corner planar calibration. Points are ordered
// top-left, top-right, bottom-right, bottom-left in pixel-edge coordinates.
struct WebcamPerspectiveCalibrationV1 final
{
    static constexpr std::uint32_t CurrentVersion = 1;
    std::uint32_t version = CurrentVersion;
    std::uint32_t sourceWidth = 0;
    std::uint32_t sourceHeight = 0;
    std::uint64_t revision = 0;
    std::array<double, 8> corners{};

    bool isValid() const noexcept
    {
        if (version != CurrentVersion || sourceWidth < 16 || sourceHeight < 16 ||
            sourceWidth > 8192 || sourceHeight > 8192 || revision == 0 ||
            static_cast<std::uint64_t>(sourceWidth) * sourceHeight > 40000000ULL)
            return false;
        std::array<std::array<double, 2>, 4> points{};
        for (std::size_t i = 0; i < 4; ++i)
        {
            const double x = corners[i * 2];
            const double y = corners[i * 2 + 1];
            if (!std::isfinite(x) || !std::isfinite(y) ||
                x < 0.0 || y < 0.0 ||
                x > static_cast<double>(sourceWidth) ||
                y > static_cast<double>(sourceHeight))
                return false;
            points[i] = {x, y};
        }
        double twiceArea = 0.0;
        double sign = 0.0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto& a = points[i];
            const auto& b = points[(i + 1) % 4];
            const auto& d = points[(i + 2) % 4];
            const double edgeX = b[0] - a[0];
            const double edgeY = b[1] - a[1];
            const double nextX = d[0] - b[0];
            const double nextY = d[1] - b[1];
            const double cross = edgeX * nextY - edgeY * nextX;
            if (!std::isfinite(cross) || std::abs(cross) < 1.0e-6)
                return false;
            const double currentSign = cross > 0.0 ? 1.0 : -1.0;
            if (sign != 0.0 && sign != currentSign)
                return false;
            sign = currentSign;
            if (std::hypot(edgeX, edgeY) < 8.0)
                return false;
            twiceArea += a[0] * b[1] - b[0] * a[1];
        }
        return std::isfinite(twiceArea) && twiceArea >= 128.0;
    }

    bool operator==(const WebcamPerspectiveCalibrationV1&) const = default;
};

struct SourceGeometryV1 final
{
    static constexpr std::uint32_t CurrentVersion = 1;

    std::uint32_t version = CurrentVersion;
    std::uint64_t revision = 0;
    std::uint32_t sourceWidth = 0;
    std::uint32_t sourceHeight = 0;
    SourceGeometrySpace space = SourceGeometrySpace::SourceFramePixels;
    bool sourceToDesktopAvailable = false;

    // Optional affine source-pixel-edge -> virtual-desktop-pixel-edge map:
    // x' = m[0] * x + m[1] * y + m[2]
    // y' = m[3] * x + m[4] * y + m[5]
    std::array<double, 6> sourceToDesktop{1.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    bool rectifiedToSourceAvailable = false;
    std::uint64_t calibrationRevision = 0;
    std::array<double, 9> rectifiedToSource{};

    bool isValid() const noexcept
    {
        if (version != CurrentVersion || revision == 0 ||
            sourceWidth == 0 || sourceHeight == 0 ||
            (space != SourceGeometrySpace::SourceFramePixels &&
             space != SourceGeometrySpace::CameraSensorPixels &&
             space != SourceGeometrySpace::ClientPixels &&
             space != SourceGeometrySpace::WindowPixels &&
             space != SourceGeometrySpace::RectifiedFramePixels))
            return false;

        if (space == SourceGeometrySpace::RectifiedFramePixels)
        {
            if (!rectifiedToSourceAvailable || calibrationRevision == 0)
                return false;
            for (const double value : rectifiedToSource)
                if (!std::isfinite(value))
                    return false;
            const auto& m = rectifiedToSource;
            const double determinant =
                m[0] * (m[4] * m[8] - m[5] * m[7]) -
                m[1] * (m[3] * m[8] - m[5] * m[6]) +
                m[2] * (m[3] * m[7] - m[4] * m[6]);
            if (!std::isfinite(determinant) || determinant == 0.0)
                return false;
            const double width = static_cast<double>(sourceWidth);
            const double height = static_cast<double>(sourceHeight);
            const std::array<std::array<double, 2>, 4> corners{{
                {{0.0, 0.0}}, {{width, 0.0}},
                {{width, height}}, {{0.0, height}}
            }};
            double denominatorSign = 0.0;
            for (const auto& point : corners)
            {
                const double denominator =
                    m[6] * point[0] + m[7] * point[1] + m[8];
                const double denominatorScale = std::max(
                    {1.0, std::abs(m[6] * point[0]),
                     std::abs(m[7] * point[1]), std::abs(m[8])});
                if (!std::isfinite(denominator) ||
                    std::abs(denominator) <= 1.0e-12 * denominatorScale)
                    return false;
                const double sign = denominator > 0.0 ? 1.0 : -1.0;
                if (denominatorSign != 0.0 && sign != denominatorSign)
                    return false;
                denominatorSign = sign;
                const double x = (m[0] * point[0] + m[1] * point[1] + m[2]) / denominator;
                const double y = (m[3] * point[0] + m[4] * point[1] + m[5]) / denominator;
                if (!std::isfinite(x) || !std::isfinite(y) ||
                    x < 0.0 || y < 0.0 || x > width || y > height)
                    return false;
            }
        }
        else
        {
            if (rectifiedToSourceAvailable || calibrationRevision != 0)
                return false;
            for (const double value : rectifiedToSource)
                if (value != 0.0)
                    return false;
        }

        if (!sourceToDesktopAvailable)
            return true;

        for (const double value : sourceToDesktop)
        {
            if (!std::isfinite(value))
                return false;
        }

        const double determinant =
            sourceToDesktop[0] * sourceToDesktop[4] -
            sourceToDesktop[1] * sourceToDesktop[3];
        if (!std::isfinite(determinant) || determinant == 0.0)
            return false;

        const double width = static_cast<double>(sourceWidth);
        const double height = static_cast<double>(sourceHeight);
        const std::array<std::array<double, 2>, 4> corners{{
            {{0.0, 0.0}}, {{width, 0.0}},
            {{width, height}}, {{0.0, height}}
        }};
        for (const auto& point : corners)
        {
            const double x = sourceToDesktop[0] * point[0] +
                sourceToDesktop[1] * point[1] + sourceToDesktop[2];
            const double y = sourceToDesktop[3] * point[0] +
                sourceToDesktop[4] * point[1] + sourceToDesktop[5];
            if (!std::isfinite(x) || !std::isfinite(y))
                return false;
        }
        return true;
    }

    bool isValidFor(std::uint32_t width, std::uint32_t height) const noexcept
    {
        return isValid() && sourceWidth == width && sourceHeight == height;
    }

    bool operator==(const SourceGeometryV1&) const = default;
};

// Clock domain for an optional source/media timestamp. Presence is the validity
// signal; Unknown must never be treated as a usable timestamp.
enum class MediaTimestampClockDomain : std::uint8_t
{
    Unknown,
    MediaTimeline
};

struct MediaTimestamp
{
    std::chrono::nanoseconds value{};
    MediaTimestampClockDomain clockDomain = MediaTimestampClockDomain::Unknown;

    bool isValid() const noexcept
    {
        return clockDomain != MediaTimestampClockDomain::Unknown;
    }

    bool operator==(const MediaTimestamp& other) const noexcept
    {
        return value == other.value && clockDomain == other.clockDomain;
    }
};

// Image returned by a source before standardization.
// The source must provide an owned or otherwise valid cv::Mat until read() returns.
struct RawFrame
{
    cv::Mat image;
    // Source/media timeline time, independent of monotonic decode-arrival time.
    // Empty for live sources or when the provider cannot report a valid value.
    std::optional<MediaTimestamp> mediaTimestamp;
    std::optional<SourceGeometryV1> geometry;
    // Monotonic source-read/decode-arrival time; never substitute media time.
    std::chrono::steady_clock::time_point capturedAt{
        std::chrono::steady_clock::now()
    };
};

// All capture modules implement this interface. Implementations can wrap
// Direct capture, recorded video, a webcam, or another future image source.
// A bounded-lifecycle claim is made per operation and per concrete backend.
// A cancellation mechanism alone is insufficient: the stop-to-return bound and
// the evidence scope must also be supplied by the implementation.
enum class SourceOperation : std::uint8_t
{
    Open,
    Read,
    Seek,
    Close
};

enum class SourceCancellationMode : std::uint8_t
{
    None,
    Cooperative,
    InterruptibleCall,
    AsynchronousAcknowledgement,
    BoundedNaturalCompletion
};

struct SourceOperationGuarantee final
{
    // Seek is optional for sources that do not expose a seek operation.
    bool required = true;
    SourceCancellationMode mode = SourceCancellationMode::None;
    std::optional<std::chrono::nanoseconds> maxStopToReturn;
    // Stable reference to the test/report establishing this backend guarantee.
    std::string evidenceId;
    // Exact supported backend/platform scope (for example, API + Windows build).
    std::string environment;

    bool isQualified() const noexcept
    {
        if (!required)
            return true;

        const bool knownMode =
            mode == SourceCancellationMode::Cooperative ||
            mode == SourceCancellationMode::InterruptibleCall ||
            mode == SourceCancellationMode::AsynchronousAcknowledgement ||
            mode == SourceCancellationMode::BoundedNaturalCompletion;
        return knownMode &&
            maxStopToReturn.has_value() &&
            *maxStopToReturn > std::chrono::nanoseconds::zero() &&
            !evidenceId.empty() &&
            !environment.empty();
    }
};

struct SourceLifecycleContract final
{
    std::uint32_t version = 1;
    SourceOperationGuarantee open;
    SourceOperationGuarantee read;
    SourceOperationGuarantee seek{false};
    SourceOperationGuarantee close;

    std::optional<SourceOperation> firstUnqualifiedOperation() const noexcept
    {
        if (!open.isQualified()) return SourceOperation::Open;
        if (!read.isQualified()) return SourceOperation::Read;
        if (!seek.isQualified()) return SourceOperation::Seek;
        if (!close.isQualified()) return SourceOperation::Close;
        return std::nullopt;
    }

    bool supportsBoundedLifecycle() const noexcept
    {
        return version == 1 && !firstUnqualifiedOperation().has_value();
    }
};

struct SourceLifecycleAdmission final
{
    bool admitted = false;
    std::optional<SourceOperation> failedOperation;
    std::string reason;
};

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

    // Fail closed by default. A backend must explicitly provide evidence for
    // every required operation before a bounded worker may admit it.
    virtual SourceLifecycleContract lifecycleContract() const
    {
        return {};
    }
};

// Shared runtime admission predicate for any future bounded source worker.
// A missing operation guarantee, bound, evidence reference, or environment
// scope rejects the source; a timeout wrapper is not represented by this API.
inline SourceLifecycleAdmission evaluateBoundedLifecycleAdmission(
    const IFrameSource& source)
{
    SourceLifecycleContract contract;
    try
    {
        contract = source.lifecycleContract();
    }
    catch (...)
    {
        return {false, std::nullopt, "Source lifecycle contract query failed"};
    }

    if (contract.version != 1)
        return {false, std::nullopt, "Unsupported source lifecycle contract version"};
    const auto failed = contract.firstUnqualifiedOperation();
    if (!failed)
        return {true, std::nullopt, {}};

    const char* operation = "unknown";
    switch (*failed)
    {
    case SourceOperation::Open: operation = "open"; break;
    case SourceOperation::Read: operation = "read"; break;
    case SourceOperation::Seek: operation = "seek"; break;
    case SourceOperation::Close: operation = "close"; break;
    }
    return {false, failed,
        std::string("Source is not eligible for bounded lifecycle: missing verified ") +
        operation + " cancellation/maximum-blocking contract"};
}

} // namespace framecore
