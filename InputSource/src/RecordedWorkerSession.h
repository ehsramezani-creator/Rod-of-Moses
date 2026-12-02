#pragma once

#ifdef _WIN32

#include "CaptureProcessAsyncController.h"
#include "FrameSource.h"

#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace inputsource
{

class RecordedWorkerSession final : public QObject
{
public:
    struct OpenInfo final
    {
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint64_t frameCount = 0;
        double fps = 0.0;
        std::uint64_t durationNanoseconds = 0;
        std::uint64_t sourceGeneration = 0;
    };

    struct Frame final
    {
        captureipc::FrameDescriptor descriptor;
        framecore::RawFrame rawFrame;
    };

    struct Outcome final
    {
        bool succeeded = false;
        bool endOfStream = false;
        std::string error;
        std::optional<OpenInfo> openInfo;
        std::optional<Frame> frame;
    };

    using Completion = std::function<void(Outcome)>;

    explicit RecordedWorkerSession(QObject* parent = nullptr);
    ~RecordedWorkerSession() override;

    RecordedWorkerSession(const RecordedWorkerSession&) = delete;
    RecordedWorkerSession& operator=(const RecordedWorkerSession&) = delete;

    bool startAndOpen(const QString& filePath, Completion completion);
    bool read(Completion completion);
    bool seek(std::uint64_t targetNanoseconds,
              std::uint64_t rangeStartNanoseconds,
              std::uint64_t rangeEndNanoseconds,
              Completion completion);
    bool shutdown(Completion completion = {});

    bool isBusy() const noexcept;
    bool isOpen() const noexcept;
    std::optional<OpenInfo> openInfo() const noexcept;

private:
    void finish(Completion completion, Outcome outcome);
    void continueShutdown();
    void finishShutdown();

    std::unique_ptr<captureipc::CaptureProcessAsyncController> controller_;
    std::optional<OpenInfo> openInfo_;
    Completion shutdownCompletion_;
    bool shutdownRequested_ = false;
    bool closeAttempted_ = false;
};

} // namespace inputsource

#endif // _WIN32
