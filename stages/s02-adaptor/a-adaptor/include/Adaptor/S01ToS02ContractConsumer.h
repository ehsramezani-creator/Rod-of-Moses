#pragma once

#include "Adaptor/AlgorithmInputSpec.h"
#include "Adaptor/InputFrameInfo.h"
#include "Adaptor/NormalizedFrame.h"
#include "Adaptor/ProcessingProfile.h"
#include "Adaptor/TemporalController.h"
#include "RodOfMoses/Contracts/S01ToS02/AcquiredFrameV1.h"

#include <chrono>
#include <memory>
#include <string>

namespace adaptor
{

struct S01ToS02ConsumerResult final
{
    bool accepted = false;
    std::string message;

    [[nodiscard]] bool succeeded() const noexcept
    {
        return accepted;
    }
};

// A snapshot of S02-owned presentation and temporal status. The facade keeps
// AdaptorProcessor private while exposing the values needed by S02's GUI.
struct S01ToS02ConsumerStatus final
{
    bool activeSession = false;
    bool hasInputFrame = false;
    InputFrameInfo inputInfo;
    TemporalController::Stats temporalStats;
};

// S02-owned facade for the exclusive, ordered S01-to-S02 producer stream.
// One instance represents one logical input stream and permits one active
// source session at a time. It deliberately hides AdaptorProcessor.
class S01ToS02ContractConsumer final
{
public:
    using SessionStarted =
        rod::contracts::s01s02::SessionStartedV1;
    using FrameAcquired =
        rod::contracts::s01s02::FrameAcquiredV1;
    using SessionEnded =
        rod::contracts::s01s02::SessionEndedV1;

    S01ToS02ContractConsumer();
    ~S01ToS02ContractConsumer();

    S01ToS02ContractConsumer(const S01ToS02ContractConsumer&) = delete;
    S01ToS02ContractConsumer& operator=(const S01ToS02ContractConsumer&) = delete;
    S01ToS02ContractConsumer(S01ToS02ContractConsumer&&) noexcept;
    S01ToS02ContractConsumer& operator=(S01ToS02ContractConsumer&&) noexcept;

    [[nodiscard]] S01ToS02ConsumerResult configure(
        const ProcessingProfile& profile,
        const AlgorithmInputSpec& algorithmSpec);

    [[nodiscard]] S01ToS02ConsumerResult beginSession(
        const SessionStarted& event);

    [[nodiscard]] S01ToS02ConsumerResult acceptFrame(
        const FrameAcquired& event);

    [[nodiscard]] S01ToS02ConsumerResult endSession(
        const SessionEnded& event);

    // Clears pending input/output but keeps the active contract session.
    // Subsequent frames must continue the same strictly increasing sequence.
    [[nodiscard]] S01ToS02ConsumerResult resetStream();

    [[nodiscard]] bool tryGetNext(
        NormalizedFrame& output,
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

    [[nodiscard]] S01ToS02ConsumerStatus status() const;
    [[nodiscard]] bool hasActiveSession() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace adaptor
