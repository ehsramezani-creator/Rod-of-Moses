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
CaptureWorkerSession::Outcome failed(std::string message)
{
    CaptureWorkerSession::Outcome outcome;
    outcome.error = std::move(message);
    return outcome;
}

framecore::SourceDescriptor makeSourceDescriptor(const captureipc::SourceConfiguration& configuration)
{
    framecore::SourceDescriptor descriptor;
    switch (configuration.type)
    {
    case captureipc::WorkerSourceType::RecordedFile:
        descriptor.sourceId = configuration.filePathUtf8;
        descriptor.displayName = configuration.filePathUtf8;
        descriptor.sourceKind = framecore::SourceKind::RecordedFile;
        descriptor.connectionKind = framecore::ConnectionKind::File;
        descriptor.backendId = "InputSourceWorker/OpenCV.VideoCapture";
        descriptor.identityStable = true;
        break;
    case captureipc::WorkerSourceType::WebcamDevice:
        descriptor.sourceId = configuration.webcamSymbolicLinkUtf8;
        descriptor.displayName = "Webcam";
        descriptor.sourceKind = framecore::SourceKind::Camera;
        descriptor.connectionKind = framecore::ConnectionKind::LocalDevice;
        descriptor.backendId = configuration.webcamSymbolicLinkUtf8.empty()
            ? "InputSourceWorker/OpenCV.TransientIndex"
            : "InputSourceWorker/MediaFoundation.SymbolicLink";
        descriptor.identityStable = !configuration.webcamSymbolicLinkUtf8.empty();
        break;
    case captureipc::WorkerSourceType::DirectWindow:
        descriptor.sourceId = "hwnd:" + std::to_string(configuration.windowHandle) +
            ":pid:" + std::to_string(configuration.targetProcessId) +
            ":created:" + std::to_string(configuration.processCreationTime);
        descriptor.displayName = configuration.windowClassUtf8;
        descriptor.sourceKind = framecore::SourceKind::ScreenCapture;
        descriptor.connectionKind = framecore::ConnectionKind::LocalDevice;
        descriptor.backendId = "InputSourceWorker/Windows.Graphics.Capture";
        descriptor.identityStable = true;
        break;
    }
    return descriptor;
}

CaptureWorkerSession::Outcome fromController(captureipc::CaptureProcessAsyncController::Result result,
                                              const captureipc::SourceConfiguration& configuration)
{
    CaptureWorkerSession::Outcome outcome;
    outcome.succeeded = result.status == captureipc::CaptureProcessAsyncController::Status::Succeeded ||
        result.status == captureipc::CaptureProcessAsyncController::Status::NoFrameYet;
    outcome.noFrameYet = result.status == captureipc::CaptureProcessAsyncController::Status::NoFrameYet;
    outcome.endOfStream = result.status == captureipc::CaptureProcessAsyncController::Status::EndOfStream;
    outcome.sourceLost = result.status == captureipc::CaptureProcessAsyncController::Status::SourceLost;
    outcome.error = std::move(result.error);

    if (result.sourceMetadata)
    {
        CaptureWorkerSession::OpenInfo info;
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
            return failed("Capture worker returned an unsupported BGR24 frame layout.");

        const auto pixels = result.frame->pixelBytes();
        if (pixels.size() != descriptor.payloadBytes ||
            descriptor.payloadBytes > static_cast<std::uint64_t>(
                std::numeric_limits<std::size_t>::max()))
            return failed("Capture worker frame payload length is inconsistent.");

        CaptureWorkerSession::Frame frame;
        frame.descriptor = descriptor;
        frame.sourceDescriptor = makeSourceDescriptor(configuration);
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
            return failed(std::string("Could not allocate/reconstruct capture frame: ") + error.what());
        }
        const auto receivedAt = std::chrono::steady_clock::now();
        frame.rawFrame.capturedAt = receivedAt;
        if (descriptor.geometry)
        {
            framecore::SourceGeometryV1 geometry;
            geometry.version = descriptor.geometry->version;
            geometry.revision = descriptor.geometry->revision;
            geometry.sourceWidth = descriptor.geometry->sourceWidth;
            geometry.sourceHeight = descriptor.geometry->sourceHeight;
            geometry.space = static_cast<framecore::SourceGeometrySpace>(
                descriptor.geometry->space);
            geometry.sourceToDesktopAvailable =
                descriptor.geometry->sourceToDesktopAvailable;
            geometry.sourceToDesktop = descriptor.geometry->sourceToDesktop;
            geometry.rectifiedToSourceAvailable =
                descriptor.geometry->rectifiedToSourceAvailable;
            geometry.calibrationRevision = descriptor.geometry->calibrationRevision;
            geometry.rectifiedToSource = descriptor.geometry->rectifiedToSource;
            frame.rawFrame.geometry = geometry;
        }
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

CaptureWorkerSession::CaptureWorkerSession(QObject* parent, bool diagnosticsEnabled)
    : QObject(parent), diagnosticsEnabled_(diagnosticsEnabled)
{
}

CaptureWorkerSession::~CaptureWorkerSession() = default;

bool CaptureWorkerSession::startAndOpen(const QString& filePath, Completion completion)
{
    if (filePath.trimmed().isEmpty())
        return false;
    const QByteArray utf8Path = filePath.toUtf8();
    captureipc::SourceConfiguration configuration;
    configuration.type = captureipc::WorkerSourceType::RecordedFile;
    configuration.filePathUtf8.assign(utf8Path.constData(), static_cast<std::size_t>(utf8Path.size()));
    return startAndOpen(std::move(configuration), std::move(completion));
}

bool CaptureWorkerSession::startAndOpen(captureipc::SourceConfiguration configuration, Completion completion)
{
    if (controller_ || shutdownRequested_)
        return false;
    std::vector<std::byte> validated;
    if (captureipc::encodeSourceConfiguration(configuration, validated) != captureipc::ProtocolError::None)
    {
        finish(std::move(completion), failed("Capture worker source configuration is invalid."));
        return true;
    }

    const QString applicationDirectory = QCoreApplication::applicationDirPath();
    const QString workerPath = QDir(applicationDirectory).filePath(QStringLiteral("InputSourceWorker.exe"));
    if (!QFileInfo::exists(workerPath))
    {
        finish(std::move(completion), failed("InputSourceWorker.exe is missing from the application directory."));
        return true;
    }

    captureipc::CaptureProcessAsyncController::Options controllerOptions;
    controllerOptions.diagnosticsEnabled = diagnosticsEnabled_;
    controller_ = std::make_unique<captureipc::CaptureProcessAsyncController>(controllerOptions);
    configuration_ = configuration;
    auto completionState = std::make_shared<Completion>(std::move(completion));
    const bool accepted = controller_->start(
        workerPath.toStdWString(), applicationDirectory.toStdWString(),
        [this, configuration = std::move(configuration), completionState]
        (captureipc::CaptureProcessAsyncController::Result result) mutable
        {
            if (shutdownRequested_) { continueShutdown(); return; }
            if (result.status != captureipc::CaptureProcessAsyncController::Status::Succeeded)
            {
                Outcome outcome = fromController(std::move(result), configuration);
                if (outcome.error.empty()) outcome.error = "Could not start the capture worker.";
                finish(std::move(*completionState), std::move(outcome));
                shutdown();
                return;
            }
            const bool openAccepted = controller_->open(configuration,
                [this, configuration, completionState]
                (captureipc::CaptureProcessAsyncController::Result openResult) mutable
                {
                    Outcome outcome = fromController(std::move(openResult), configuration);
                    if (outcome.succeeded && outcome.openInfo)
                        openInfo_ = outcome.openInfo;
                    else
                    {
                        outcome.succeeded = false;
                        if (outcome.error.empty()) outcome.error = "Capture worker did not return valid source metadata.";
                    }
                    finish(std::move(*completionState), std::move(outcome));
                    if (shutdownRequested_) continueShutdown();
                    else if (!openInfo_) shutdown();
                });
            if (!openAccepted)
            {
                finish(std::move(*completionState), failed("Capture worker rejected the Open operation."));
                shutdown();
            }
        });
    if (!accepted) { controller_.reset(); configuration_.reset(); return false; }
    return true;
}

bool CaptureWorkerSession::read(Completion completion)
{
    if (!controller_ || shutdownRequested_ || !controller_->sourceOpen() ||
        controller_->isBusy())
        return false;

    return controller_->read(
        [this, completion = std::move(completion)](
            captureipc::CaptureProcessAsyncController::Result result) mutable
        {
            Outcome outcome = fromController(std::move(result), configuration_.value_or(captureipc::SourceConfiguration{}));
            if (outcome.succeeded && !outcome.noFrameYet && !outcome.frame)
            {
                outcome.succeeded = false;
                outcome.error = "Capture worker returned success without a frame or NoFrameYet status.";
            }
            finish(std::move(completion), std::move(outcome));
            if (shutdownRequested_)
                continueShutdown();
        });
}

bool CaptureWorkerSession::requestDiagnostics(
    std::uint64_t afterCursor, Completion completion)
{
    return requestDiagnostics(afterCursor, 0, std::move(completion));
}

bool CaptureWorkerSession::requestDiagnostics(
    std::uint64_t afterCursor, std::uint64_t parentAfterCursor,
    Completion completion)
{
    if (!controller_ || !diagnosticsEnabled_ || shutdownRequested_ ||
        controller_->isBusy())
        return false;

    return controller_->requestDiagnostics(afterCursor, parentAfterCursor,
        [this, completion = std::move(completion)](
            captureipc::CaptureProcessAsyncController::Result result) mutable
        {
            Outcome outcome = fromController(
                std::move(result),
                configuration_.value_or(captureipc::SourceConfiguration{}));
            finish(std::move(completion), std::move(outcome));
        });
}

bool CaptureWorkerSession::seek(
    std::uint64_t targetNanoseconds,
    std::uint64_t rangeStartNanoseconds,
    std::uint64_t rangeEndNanoseconds,
    Completion completion)
{
    if (!controller_ || shutdownRequested_ || !controller_->sourceOpen() || controller_->isBusy() ||
        !configuration_ || configuration_->type != captureipc::WorkerSourceType::RecordedFile)
        return false;

    return controller_->seek(targetNanoseconds, rangeStartNanoseconds, rangeEndNanoseconds,
        [this, completion = std::move(completion)](
            captureipc::CaptureProcessAsyncController::Result result) mutable
        {
            Outcome outcome = fromController(std::move(result), configuration_.value_or(captureipc::SourceConfiguration{}));
            finish(std::move(completion), std::move(outcome));
            if (shutdownRequested_)
                continueShutdown();
        });
}

bool CaptureWorkerSession::shutdown(Completion completion)
{
    if (!controller_)
    {
        finish(std::move(completion), Outcome{true});
        return true;
    }
    if (shutdownRequested_)
    {
        if (!completion)
            return true;
        if (shutdownCompletion_)
            return false;
        shutdownCompletion_ = std::move(completion);
        return true;
    }

    shutdownRequested_ = true;
    closeAttempted_ = false;
    shutdownCompletion_ = std::move(completion);
    continueShutdown();
    return true;
}

void CaptureWorkerSession::continueShutdown()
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
            shutdownDiagnostics_ = std::move(result.workerDiagnostics);
            parentShutdownDiagnostics_ = std::move(result.parentDiagnostics);
            shutdownError_ = std::move(result.error);
            if (diagnosticsEnabled_ && !shutdownDiagnostics_ && shutdownError_.empty())
                shutdownError_ = "Worker stopped without returning its final diagnostics snapshot.";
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
            Outcome outcome = failed(
                "Worker supervisor rejected shutdown in its current state; process state is retained.");
            finish(std::move(shutdownCompletion_), std::move(outcome));
            return;
        }
        return;
    }

    if (state == captureipc::CaptureProcessAsyncController::State::Unreaped)
    {
        Outcome outcome = failed(
            "Worker supervisor reports an unreaped process; worker and controller state are retained.");
        finish(std::move(shutdownCompletion_), std::move(outcome));
        return;
    }

    if (state == captureipc::CaptureProcessAsyncController::State::Stopped ||
        state == captureipc::CaptureProcessAsyncController::State::NotStarted)
        finishShutdown();
}

void CaptureWorkerSession::finishShutdown()
{
    openInfo_.reset();
    configuration_.reset();
    QTimer::singleShot(0, this, [this]()
    {
        controller_.reset();
        shutdownRequested_ = false;
        closeAttempted_ = false;
        Completion completion = std::move(shutdownCompletion_);
        Outcome outcome;
        outcome.succeeded = shutdownError_.empty();
        outcome.error = std::move(shutdownError_);
        outcome.diagnosticsSnapshot = std::move(shutdownDiagnostics_);
        outcome.parentDiagnosticsSnapshot = std::move(parentShutdownDiagnostics_);
        finish(std::move(completion), std::move(outcome));
    });
}

void CaptureWorkerSession::finish(Completion completion, Outcome outcome)
{
    if (completion)
        completion(std::move(outcome));
}

bool CaptureWorkerSession::isBusy() const noexcept
{
    return controller_ && controller_->isBusy();
}

bool CaptureWorkerSession::isOpen() const noexcept
{
    return controller_ && controller_->sourceOpen();
}

std::optional<CaptureWorkerSession::OpenInfo> CaptureWorkerSession::openInfo() const noexcept
{
    return openInfo_;
}

DWORD CaptureWorkerSession::workerProcessId() const noexcept
{
    return controller_ ? controller_->workerProcessId() : 0;
}

std::optional<captureipc::SourceConfiguration> CaptureWorkerSession::sourceConfiguration() const
{
    return configuration_;
}

bool CaptureWorkerSession::close(Completion completion)
{
    if (!controller_ || shutdownRequested_ || !controller_->sourceOpen() || controller_->isBusy())
        return false;
    return controller_->close([this, completion = std::move(completion)](captureipc::CaptureProcessAsyncController::Result result) mutable
    {
        Outcome outcome = fromController(std::move(result), configuration_.value_or(captureipc::SourceConfiguration{}));
        if (outcome.succeeded) openInfo_.reset();
        finish(std::move(completion), std::move(outcome));
    });
}
} // namespace inputsource

#endif // _WIN32
