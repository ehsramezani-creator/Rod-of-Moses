#include "RecordedWorkerSession.h"

#ifdef _WIN32

#include <QCoreApplication>
#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QTimer>
#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <exception>
#include <limits>
#include <utility>

namespace inputsource
{
namespace
{
RecordedWorkerSession::Outcome failed(std::string message)
{
    RecordedWorkerSession::Outcome outcome;
    outcome.error = std::move(message);
    return outcome;
}

RecordedWorkerSession::Outcome fromController(captureipc::CaptureProcessAsyncController::Result result)
{
    RecordedWorkerSession::Outcome outcome;
    outcome.succeeded = result.status == captureipc::CaptureProcessAsyncController::Status::Succeeded;
    outcome.endOfStream = result.status == captureipc::CaptureProcessAsyncController::Status::EndOfStream;
    if (result.status == captureipc::CaptureProcessAsyncController::Status::NoFrameYet)
        outcome.error = "Recorded worker returned a live-source NoFrameYet status.";
    if (result.status == captureipc::CaptureProcessAsyncController::Status::SourceLost)
        outcome.error = "Recorded worker reported SourceLost.";
    outcome.error = std::move(result.error);

    if (result.sourceMetadata)
    {
        RecordedWorkerSession::OpenInfo info;
        info.width = result.sourceMetadata->width;
        info.height = result.sourceMetadata->height;
        info.frameCount = result.sourceMetadata->frameCount;
        info.fps = static_cast<double>(result.sourceMetadata->fpsMicro) / 1.0e6;
        info.durationNanoseconds = result.sourceMetadata->durationNanoseconds;
        info.sourceGeneration = result.sourceMetadata->sourceGeneration;
        outcome.openInfo = info;
    }

    if (result.frame)
    {
        const auto& descriptor = result.frame->descriptor;
        if (descriptor.pixelFormat != captureipc::PixelFormat::Bgr24 ||
            descriptor.width == 0 || descriptor.height == 0 ||
            descriptor.rowStride != descriptor.width * 3U ||
            descriptor.payloadBytes != static_cast<std::uint64_t>(descriptor.rowStride) *
                descriptor.height)
            return failed("Recorded worker returned an unsupported BGR24 frame layout.");

        const auto pixels = result.frame->pixelBytes();
        if (pixels.size() != descriptor.payloadBytes ||
            descriptor.payloadBytes > static_cast<std::uint64_t>(
                std::numeric_limits<std::size_t>::max()))
            return failed("Recorded worker frame payload length is inconsistent.");

        RecordedWorkerSession::Frame frame;
        frame.descriptor = descriptor;
        try
        {
            frame.rawFrame.image.create(static_cast<int>(descriptor.height),
                                        static_cast<int>(descriptor.width), CV_8UC3);
            const auto rowBytes = static_cast<std::size_t>(descriptor.rowStride);
            for (std::uint32_t row = 0; row < descriptor.height; ++row)
            {
                std::memcpy(frame.rawFrame.image.ptr(static_cast<int>(row)),
                            pixels.data() + static_cast<std::size_t>(row) * rowBytes,
                            rowBytes);
            }
        }
        catch (const std::exception& error)
        {
            return failed(std::string("Could not allocate/reconstruct Recorded frame: ") + error.what());
        }
        const auto receivedAt = std::chrono::steady_clock::now();
        frame.rawFrame.capturedAt = receivedAt;
        LARGE_INTEGER currentQpc{};
        if (descriptor.qpcFrequency > 0 && descriptor.capturedQpcTicks >= 0 &&
            QueryPerformanceCounter(&currentQpc) &&
            currentQpc.QuadPart >= descriptor.capturedQpcTicks)
        {
            const long double elapsedNanoseconds =
                static_cast<long double>(currentQpc.QuadPart - descriptor.capturedQpcTicks) *
                1.0e9L / static_cast<long double>(descriptor.qpcFrequency);
            if (elapsedNanoseconds >= 0.0L &&
                elapsedNanoseconds <= static_cast<long double>(
                    std::numeric_limits<std::int64_t>::max()))
            {
                frame.rawFrame.capturedAt = receivedAt -
                    std::chrono::nanoseconds(static_cast<std::int64_t>(elapsedNanoseconds));
            }
        }
        if (descriptor.mediaTimestampDomain == captureipc::MediaTimestampDomain::MediaTimeline)
        {
            frame.rawFrame.mediaTimestamp = framecore::MediaTimestamp{
                std::chrono::nanoseconds(descriptor.mediaTimestampNanoseconds),
                framecore::MediaTimestampClockDomain::MediaTimeline
            };
        }
        outcome.frame = std::move(frame);
    }
    return outcome;
}
} // namespace

RecordedWorkerSession::RecordedWorkerSession(QObject* parent)
    : QObject(parent)
{
}

RecordedWorkerSession::~RecordedWorkerSession() = default;

bool RecordedWorkerSession::startAndOpen(const QString& filePath, Completion completion)
{
    if (controller_ || filePath.trimmed().isEmpty() || shutdownRequested_)
        return false;

    const QString applicationDirectory = QCoreApplication::applicationDirPath();
    const QString workerPath = QDir(applicationDirectory).filePath(
        QStringLiteral("InputSourceWorker.exe"));
    if (!QFileInfo::exists(workerPath))
    {
        finish(std::move(completion),
               failed("InputSourceWorker.exe is missing from the application directory."));
        return true;
    }

    controller_ = std::make_unique<captureipc::CaptureProcessAsyncController>();
    const QString workingDirectory = applicationDirectory;
    const QByteArray utf8Path = filePath.toUtf8();
    captureipc::SourceConfiguration configuration;
    configuration.type = captureipc::WorkerSourceType::RecordedFile;
    configuration.filePathUtf8.assign(utf8Path.constData(),
                                      static_cast<std::size_t>(utf8Path.size()));
    auto completionState = std::make_shared<Completion>(std::move(completion));

    const bool accepted = controller_->start(
        workerPath.toStdWString(), workingDirectory.toStdWString(),
        [this, configuration = std::move(configuration), completionState]
        (captureipc::CaptureProcessAsyncController::Result result) mutable
        {
            if (shutdownRequested_)
            {
                continueShutdown();
                return;
            }
            if (result.status != captureipc::CaptureProcessAsyncController::Status::Succeeded)
            {
                Outcome outcome = fromController(std::move(result));
                if (outcome.error.empty())
                    outcome.error = "Could not start the Recorded capture worker.";
                finish(std::move(*completionState), std::move(outcome));
                shutdown();
                return;
            }

            const bool openAccepted = controller_->open(std::move(configuration),
                [this, completionState](
                    captureipc::CaptureProcessAsyncController::Result openResult) mutable
                {
                    Outcome outcome = fromController(std::move(openResult));
                    if (outcome.succeeded && outcome.openInfo)
                        openInfo_ = outcome.openInfo;
                    else
                    {
                        outcome.succeeded = false;
                        if (outcome.error.empty())
                            outcome.error = "Recorded worker did not return valid source metadata.";
                    }
                    finish(std::move(*completionState), std::move(outcome));
                    if (shutdownRequested_)
                        continueShutdown();
                    else if (!openInfo_)
                        shutdown();
                });
            if (!openAccepted)
            {
                finish(std::move(*completionState),
                       failed("Recorded worker rejected the Open operation."));
                shutdown();
            }
        });

    if (!accepted)
    {
        controller_.reset();
        return false;
    }
    return true;
}

bool RecordedWorkerSession::read(Completion completion)
{
    if (!controller_ || shutdownRequested_ || !controller_->sourceOpen() ||
        controller_->isBusy())
        return false;

    return controller_->read(
        [this, completion = std::move(completion)](
            captureipc::CaptureProcessAsyncController::Result result) mutable
        {
            Outcome outcome = fromController(std::move(result));
            if (outcome.succeeded && !outcome.frame)
            {
                outcome.succeeded = false;
                outcome.error = "Recorded worker returned success without a frame.";
            }
            finish(std::move(completion), std::move(outcome));
            if (shutdownRequested_)
                continueShutdown();
        });
}

bool RecordedWorkerSession::seek(
    std::uint64_t targetNanoseconds,
    std::uint64_t rangeStartNanoseconds,
    std::uint64_t rangeEndNanoseconds,
    Completion completion)
{
    if (!controller_ || shutdownRequested_ || !controller_->sourceOpen() ||
        controller_->isBusy())
        return false;

    return controller_->seek(targetNanoseconds, rangeStartNanoseconds, rangeEndNanoseconds,
        [this, completion = std::move(completion)](
            captureipc::CaptureProcessAsyncController::Result result) mutable
        {
            Outcome outcome = fromController(std::move(result));
            finish(std::move(completion), std::move(outcome));
            if (shutdownRequested_)
                continueShutdown();
        });
}

bool RecordedWorkerSession::shutdown(Completion completion)
{
    if (!controller_)
    {
        finish(std::move(completion), Outcome{true});
        return true;
    }
    if (shutdownRequested_)
        return false;

    shutdownRequested_ = true;
    closeAttempted_ = false;
    shutdownCompletion_ = std::move(completion);
    continueShutdown();
    return true;
}

void RecordedWorkerSession::continueShutdown()
{
    if (!controller_ || controller_->isBusy())
        return;

    const auto state = controller_->state();
    if (controller_->sourceOpen() &&
        state == captureipc::CaptureProcessAsyncController::State::Running &&
        !closeAttempted_)
    {
        closeAttempted_ = true;
        if (!controller_->close([this](captureipc::CaptureProcessAsyncController::Result)
        {
            continueShutdown();
        }))
        {
            // Shutdown itself also closes the source; proceed without releasing worker state.
            continueShutdown();
        }
        return;
    }

    if (state == captureipc::CaptureProcessAsyncController::State::Running ||
        state == captureipc::CaptureProcessAsyncController::State::Failed)
    {
        if (!controller_->shutdown([this](captureipc::CaptureProcessAsyncController::Result result)
        {
            if (result.hasWorkerState &&
                result.workerState == captureipc::CaptureProcessSupervisorState::Stopped)
            {
                finishShutdown();
                return;
            }

            Outcome outcome = failed(result.error.empty()
                ? "Worker shutdown did not confirm process termination."
                : result.error);
            finish(std::move(shutdownCompletion_), std::move(outcome));
            // Retain the controller and all process state when termination is unconfirmed.
        }))
        {
            // Keep the controller alive if the process could not be confirmed stopped.
            return;
        }
        return;
    }

    if (state == captureipc::CaptureProcessAsyncController::State::Stopped ||
        state == captureipc::CaptureProcessAsyncController::State::NotStarted)
        finishShutdown();
}

void RecordedWorkerSession::finishShutdown()
{
    openInfo_.reset();
    QTimer::singleShot(0, this, [this]()
    {
        controller_.reset();
        shutdownRequested_ = false;
        closeAttempted_ = false;
        Completion completion = std::move(shutdownCompletion_);
        finish(std::move(completion), Outcome{true});
    });
}

void RecordedWorkerSession::finish(Completion completion, Outcome outcome)
{
    if (completion)
        completion(std::move(outcome));
}

bool RecordedWorkerSession::isBusy() const noexcept
{
    return controller_ && controller_->isBusy();
}

bool RecordedWorkerSession::isOpen() const noexcept
{
    return controller_ && controller_->sourceOpen();
}

std::optional<RecordedWorkerSession::OpenInfo> RecordedWorkerSession::openInfo() const noexcept
{
    return openInfo_;
}
} // namespace inputsource

#endif // _WIN32
