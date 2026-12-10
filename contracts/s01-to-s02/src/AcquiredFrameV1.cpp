#include "RodOfMoses/Contracts/S01ToS02/AcquiredFrameV1.h"

#include <cmath>
#include <utility>

namespace rod::contracts::s01s02
{
namespace
{

ContractValidationResult reject(ContractValidationCode code, const char* message)
{
    return {code, message};
}

bool isValidSourceKind(SourceKindV1 kind)
{
    switch (kind)
    {
    case SourceKindV1::Unknown:
    case SourceKindV1::Camera:
    case SourceKindV1::ScreenCapture:
    case SourceKindV1::RecordedFile:
    case SourceKindV1::NetworkStream:
        return true;
    }
    return false;
}

bool isValidConnectionKind(ConnectionKindV1 kind)
{
    switch (kind)
    {
    case ConnectionKindV1::Unknown:
    case ConnectionKindV1::USB:
    case ConnectionKindV1::WiFi:
    case ConnectionKindV1::Network:
    case ConnectionKindV1::VirtualDevice:
    case ConnectionKindV1::LocalDevice:
    case ConnectionKindV1::File:
        return true;
    }
    return false;
}

bool isValidSourceMetadata(const SourceMetadataV1& source)
{
    return !source.sourceName.empty()
        && !source.displayName.empty()
        && std::isfinite(source.nominalFps)
        && source.nominalFps >= 0.0
        && isValidSourceKind(source.sourceKind)
        && isValidConnectionKind(source.connectionKind);
}

bool isValidEndReason(SessionEndReasonV1 reason)
{
    switch (reason)
    {
    case SessionEndReasonV1::UserStopped:
    case SessionEndReasonV1::EndOfStream:
    case SessionEndReasonV1::SourceLost:
    case SessionEndReasonV1::OpenFailed:
    case SessionEndReasonV1::RetirementFailed:
    case SessionEndReasonV1::Replaced:
        return true;
    }
    return false;
}

} // namespace

ContractValidationResult AcquiredFrameStreamValidatorV1::accept(
    const SessionStartedV1& event)
{
    if (event.contractVersion != AcquiredFrameContractVersion)
        return reject(ContractValidationCode::UnsupportedVersion,
            "Unsupported S01-to-S02 session-start contract version.");
    if (event.sessionId.empty())
        return reject(ContractValidationCode::InvalidSessionId,
            "Session ID must not be empty.");
    if (event.generation == 0)
        return reject(ContractValidationCode::InvalidGeneration,
            "Session generation must be greater than zero.");
    if (!isValidSourceMetadata(event.source))
        return reject(ContractValidationCode::InvalidSourceMetadata,
            "Session source metadata is incomplete or contains invalid values.");
    if (active_)
        return reject(ContractValidationCode::SessionAlreadyActive,
            "A session is already active; end it before starting another.");
    if (event.generation <= lastGeneration_)
        return reject(ContractValidationCode::StaleGeneration,
            "Session generation must increase monotonically.");

    active_ = true;
    activeSessionId_ = event.sessionId;
    activeGeneration_ = event.generation;
    lastGeneration_ = event.generation;
    lastSequence_ = 0;
    return {};
}

ContractValidationResult AcquiredFrameStreamValidatorV1::accept(
    const FrameAcquiredV1& event)
{
    if (event.contractVersion != AcquiredFrameContractVersion)
        return reject(ContractValidationCode::UnsupportedVersion,
            "Unsupported S01-to-S02 acquired-frame contract version.");
    if (!active_)
        return reject(ContractValidationCode::NoActiveSession,
            "A frame cannot be accepted without an active session.");
    if (event.sessionId != activeSessionId_)
        return reject(ContractValidationCode::SessionMismatch,
            "Frame session ID does not match the active session.");
    if (event.generation != activeGeneration_)
        return reject(ContractValidationCode::StaleGeneration,
            "Frame generation does not match the active generation.");
    if (event.sequence == 0 || event.sequence <= lastSequence_)
        return reject(ContractValidationCode::InvalidSequence,
            "Frame sequence must be nonzero and strictly increasing.");
    if (event.image.empty() || event.image.type() != CV_8UC3 ||
        event.image.cols <= 0 || event.image.rows <= 0)
        return reject(ContractValidationCode::InvalidImage,
            "Frame image must be a non-empty CV_8UC3 BGR image.");

    lastSequence_ = event.sequence;
    return {};
}

ContractValidationResult AcquiredFrameStreamValidatorV1::accept(
    const SessionEndedV1& event)
{
    if (event.contractVersion != AcquiredFrameContractVersion)
        return reject(ContractValidationCode::UnsupportedVersion,
            "Unsupported S01-to-S02 session-end contract version.");
    if (!active_)
        return reject(ContractValidationCode::NoActiveSession,
            "A session cannot end when no session is active.");
    if (event.sessionId != activeSessionId_)
        return reject(ContractValidationCode::SessionMismatch,
            "Session-end ID does not match the active session.");
    if (event.generation != activeGeneration_)
        return reject(ContractValidationCode::StaleGeneration,
            "Session-end generation does not match the active generation.");
    if (!isValidEndReason(event.reason))
        return reject(ContractValidationCode::InvalidEndReason,
            "Session-end reason is not a defined V1 value.");

    active_ = false;
    activeSessionId_.clear();
    activeGeneration_ = 0;
    lastSequence_ = 0;
    return {};
}

} // namespace rod::contracts::s01s02
