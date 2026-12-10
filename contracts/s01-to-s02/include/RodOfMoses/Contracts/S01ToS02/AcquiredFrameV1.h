#pragma once

#include <opencv2/core/mat.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace rod::contracts::s01s02
{

inline constexpr std::uint32_t AcquiredFrameContractVersion = 1;

enum class MediaClockDomainV1 : std::uint8_t
{
    Unknown = 0,
    SourcePresentationTime = 1,
    SourceDecodeTime = 2
};

struct MediaTimestampV1
{
    std::int64_t nanoseconds = 0;
    MediaClockDomainV1 clockDomain = MediaClockDomainV1::Unknown;
};

enum class SessionEndReasonV1 : std::uint8_t
{
    UserStopped = 1,
    EndOfStream = 2,
    SourceLost = 3,
    OpenFailed = 4,
    RetirementFailed = 5,
    Replaced = 6
};

enum class SourceKindV1 : std::uint8_t
{
    Unknown = 0,
    Camera = 1,
    ScreenCapture = 2,
    RecordedFile = 3,
    NetworkStream = 4
};

enum class ConnectionKindV1 : std::uint8_t
{
    Unknown = 0,
    USB = 1,
    WiFi = 2,
    Network = 3,
    VirtualDevice = 4,
    LocalDevice = 5,
    File = 6
};

// Source facts required by S02, expressed without importing S01/FrameCore types.
// These values describe the active session and remain stable for its lifetime.
struct SourceMetadataV1
{
    std::string sourceName = "Unknown";
    std::string displayName = "Unknown";
    std::string sourceId;
    SourceKindV1 sourceKind = SourceKindV1::Unknown;
    ConnectionKindV1 connectionKind = ConnectionKindV1::Unknown;
    std::string backendId;
    bool available = true;
    bool identityStable = false;
    double nominalFps = 0.0;
};

struct SessionStartedV1
{
    std::uint32_t contractVersion = AcquiredFrameContractVersion;
    std::string sessionId;
    std::uint64_t generation = 0;
    SourceMetadataV1 source;
};

struct FrameAcquiredV1
{
    std::uint32_t contractVersion = AcquiredFrameContractVersion;
    std::string sessionId;
    std::uint64_t generation = 0;
    std::uint64_t sequence = 0;
    // Optional source-position frame number; zero means use sequence.
    std::uint64_t displayFrameNumber = 0;
    cv::Mat image;
    std::chrono::steady_clock::time_point capturedAt{};
    std::optional<MediaTimestampV1> mediaTimestamp;

    FrameAcquiredV1() = default;

    // OpenCV Mat copies are shallow by default. Contract values deliberately
    // use deep-copy semantics so the payload owns independent pixel storage.
    FrameAcquiredV1(const FrameAcquiredV1& other)
        : contractVersion(other.contractVersion),
          sessionId(other.sessionId),
          generation(other.generation),
          sequence(other.sequence),
          displayFrameNumber(other.displayFrameNumber),
          image(other.image.clone()),
          capturedAt(other.capturedAt),
          mediaTimestamp(other.mediaTimestamp)
    {
    }

    FrameAcquiredV1& operator=(const FrameAcquiredV1& other)
    {
        if (this != &other)
        {
            cv::Mat independentImage = other.image.clone();
            contractVersion = other.contractVersion;
            sessionId = other.sessionId;
            generation = other.generation;
            sequence = other.sequence;
            displayFrameNumber = other.displayFrameNumber;
            image = std::move(independentImage);
            capturedAt = other.capturedAt;
            mediaTimestamp = other.mediaTimestamp;
        }
        return *this;
    }

    FrameAcquiredV1(FrameAcquiredV1&&) noexcept = default;
    FrameAcquiredV1& operator=(FrameAcquiredV1&&) noexcept = default;
};

struct SessionEndedV1
{
    std::uint32_t contractVersion = AcquiredFrameContractVersion;
    std::string sessionId;
    std::uint64_t generation = 0;
    SessionEndReasonV1 reason = SessionEndReasonV1::UserStopped;
    std::string diagnostic;
};

enum class ContractValidationCode
{
    None,
    UnsupportedVersion,
    InvalidSessionId,
    InvalidGeneration,
    SessionAlreadyActive,
    NoActiveSession,
    SessionMismatch,
    StaleGeneration,
    InvalidImage,
    InvalidSequence,
    InvalidSourceMetadata,
    InvalidEndReason
};

struct ContractValidationResult
{
    ContractValidationCode code = ContractValidationCode::None;
    std::string message;

    [[nodiscard]] bool accepted() const noexcept
    {
        return code == ContractValidationCode::None;
    }
};

// Stateful validator for one ordered producer stream. Sequence gaps are
// accepted and preserved; values are never renumbered by this validator.
class AcquiredFrameStreamValidatorV1
{
public:
    [[nodiscard]] ContractValidationResult accept(const SessionStartedV1& event);
    [[nodiscard]] ContractValidationResult accept(const FrameAcquiredV1& event);
    [[nodiscard]] ContractValidationResult accept(const SessionEndedV1& event);

    [[nodiscard]] bool hasActiveSession() const noexcept { return active_; }
    [[nodiscard]] std::uint64_t lastGeneration() const noexcept { return lastGeneration_; }
    [[nodiscard]] std::uint64_t lastSequence() const noexcept { return lastSequence_; }

private:
    bool active_ = false;
    std::string activeSessionId_;
    std::uint64_t activeGeneration_ = 0;
    std::uint64_t lastGeneration_ = 0;
    std::uint64_t lastSequence_ = 0;
};

} // namespace rod::contracts::s01s02
