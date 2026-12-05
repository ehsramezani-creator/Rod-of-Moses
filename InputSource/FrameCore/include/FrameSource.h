#pragma once

#include <opencv2/core/mat.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace framecore
{
namespace diagnostics { class Collector; }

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
    virtual void setDiagnosticsContext(diagnostics::Collector*, std::uint64_t,
                                       std::uint64_t) noexcept {}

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
