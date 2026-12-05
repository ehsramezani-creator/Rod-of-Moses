#include "CapturePipeline.h"

#ifdef _WIN32

#include "AdaptorForwardingGate.h"

#include <QMetaObject>
#include <QTimer>

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

namespace inputsource
{
namespace
{
framecore::SourceDescriptor descriptorFor(
    const captureipc::SourceConfiguration& configuration,
    const QString& sourceLabel)
{
    framecore::SourceDescriptor descriptor;
    descriptor.displayName = sourceLabel.toStdString();
    switch (configuration.type)
    {
    case captureipc::WorkerSourceType::RecordedFile:
        descriptor.sourceId = configuration.filePathUtf8;
        descriptor.sourceKind = framecore::SourceKind::RecordedFile;
        descriptor.connectionKind = framecore::ConnectionKind::File;
        descriptor.backendId = "InputSourceWorker/OpenCV.VideoCapture";
        descriptor.identityStable = true;
        break;
    case captureipc::WorkerSourceType::WebcamDevice:
        descriptor.sourceId = configuration.webcamSymbolicLinkUtf8.empty()
            ? "webcam-index:" + std::to_string(configuration.cameraIndex) +
                ":backend:" + std::to_string(configuration.cameraBackend)
            : configuration.webcamSymbolicLinkUtf8;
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
        descriptor.sourceKind = framecore::SourceKind::ScreenCapture;
        descriptor.connectionKind = framecore::ConnectionKind::LocalDevice;
        descriptor.backendId = "InputSourceWorker/Windows.Graphics.Capture";
        descriptor.identityStable = true;
        break;
    }
    return descriptor;
}
} // namespace

CapturePipeline::CapturePipeline(QObject* presentationContext, EventHandler handler,
    SessionFactory sessionFactory)
    : QObject(nullptr),
      presentationContext_(presentationContext),
      eventHandler_(std::move(handler)),
      sessionFactory_(std::move(sessionFactory))
{
    if (!sessionFactory_)
        sessionFactory_ = [] { return std::make_unique<CaptureWorkerSession>(); };
}

CapturePipeline::~CapturePipeline() = default;

void CapturePipeline::post(std::function<void()> operation)
{
    if (!operation)
        return;
    QMetaObject::invokeMethod(this,
        [this, operation = std::move(operation)]() mutable { operation(); },
        Qt::QueuedConnection);
}

void CapturePipeline::publish(Event event)
{
    if (presentationContext_.isNull() || !eventHandler_)
        return;

    const QPointer<QObject> context = presentationContext_;
    const EventHandler handler = eventHandler_;
    QMetaObject::invokeMethod(context.data(),
        [context, handler, event = std::move(event)]() mutable
        {
            if (!context.isNull() && handler)
                handler(std::move(event));
        },
        Qt::QueuedConnection);
}

void CapturePipeline::initialize()
{
    post([this]
    {
        if (initialized_)
            return;
        timer_ = std::make_unique<QTimer>(this);
        timer_->setTimerType(Qt::PreciseTimer);
        QObject::connect(timer_.get(), &QTimer::timeout, this,
            [this] { requestFrameOnThread(); });
        forwardingGate_ = std::make_unique<AdaptorForwardingGate>();
        adaptor::ProcessingProfile profile;
        adaptor::AlgorithmInputSpec inputSpec;
        const auto configured = adaptorProcessor_.configure(profile, inputSpec);
        initialized_ = configured.succeeded();
        Event event;
        event.epoch = epoch_;
        if (!initialized_)
        {
            event.type = EventType::Error;
            event.message = configured.errors.empty()
                ? QStringLiteral("Adaptor pipeline initialization failed.")
                : QString::fromStdString(configured.errors.front());
        }
        else
        {
            event.type = EventType::AdaptorUpdated;
            event.message = QStringLiteral("Adaptor pipeline initialized.");
        }
        publish(std::move(event));
    });
}

std::uint64_t CapturePipeline::open(
    captureipc::SourceConfiguration configuration,
    QString sourceLabel)
{
    const auto requestEpoch = requestedEpoch_.fetch_add(1) + 1;
    post([this, configuration = std::move(configuration),
          sourceLabel = std::move(sourceLabel), requestEpoch]() mutable
    {
        openOnThread(std::move(configuration), std::move(sourceLabel), requestEpoch);
    });
    return requestEpoch;
}

void CapturePipeline::openOnThread(
    captureipc::SourceConfiguration configuration,
    QString sourceLabel,
    std::uint64_t requestEpoch)
{
    epoch_ = requestEpoch;
    if (!initialized_)
    {
        Event event;
        event.type = EventType::Error;
        event.epoch = epoch_;
        event.sourceLabel = sourceLabel;
        event.message = QStringLiteral("Capture pipeline initialization has not completed.");
        publish(std::move(event));
        Event stopped;
        stopped.type = EventType::Stopped;
        stopped.epoch = epoch_;
        publish(std::move(stopped));
        return;
    }
    if (lockedAfterUnconfirmedShutdown_ || shutdownRequested_)
    {
        Event event;
        event.type = EventType::Error;
        event.epoch = epoch_;
        event.sourceLabel = std::move(sourceLabel);
        event.message = QStringLiteral("Capture pipeline is locked or shutting down; a new source was not opened.");
        publish(std::move(event));
        return;
    }
    playbackActive_ = false;
    if (timer_)
        timer_->stop();
    readPending_ = false;
    pendingSeek_.reset();
    awaitingPresentationAck_ = false;
    awaitingPresentationSequence_ = 0;
    latestFrame_.reset();
    latestSourceDescriptor_ = {};
    latestSourceLabel_.clear();
    sourceGeneration_ = 0;
    nominalFps_ = 0.0;
    processingSequence_ = 0;
    pendingOpen_ = PendingOpen{
        std::move(configuration), std::move(sourceLabel), epoch_};
    if (!session_)
    {
        beginPendingOpen();
        return;
    }
    retireCurrentSession();
}

void CapturePipeline::beginPendingOpen()
{
    if (!pendingOpen_ || session_ || retirementPending_ ||
        lockedAfterUnconfirmedShutdown_ || shutdownRequested_)
        return;

    PendingOpen request = std::move(*pendingOpen_);
    pendingOpen_.reset();
    if (request.epoch != epoch_)
        return;

    session_ = sessionFactory_ ? sessionFactory_() : nullptr;
    if (!session_)
    {
        Event event;
        event.type = EventType::Error;
        event.epoch = request.epoch;
        event.sourceLabel = request.sourceLabel;
        event.message = QStringLiteral("Capture pipeline session factory returned no session.");
        publish(std::move(event));
        Event stopped;
        stopped.type = EventType::Stopped;
        stopped.epoch = request.epoch;
        stopped.sourceLabel = request.sourceLabel;
        publish(std::move(stopped));
        return;
    }
    const auto requestEpoch = request.epoch;
    const auto configuration = request.configuration;
    const QString sourceLabel = request.sourceLabel;
    const bool accepted = session_->startAndOpen(
        std::move(request.configuration),
        [this, requestEpoch, configuration, sourceLabel]
        (CaptureWorkerSession::Outcome outcome) mutable
        {
            if (requestEpoch != epoch_)
                return;
            if (!outcome.succeeded || !outcome.openInfo)
            {
                Event event;
                event.type = EventType::Error;
                event.epoch = requestEpoch;
                event.sourceLabel = sourceLabel;
                event.message = QString::fromStdString(outcome.error.empty()
                    ? "Capture worker Open returned no source metadata."
                    : outcome.error);
                publish(std::move(event));
                QMetaObject::invokeMethod(this, [this, requestEpoch]
                {
                    if (requestEpoch == epoch_)
                retireCurrentSession();
                }, Qt::QueuedConnection);
                return;
            }

            sourceGeneration_ = outcome.openInfo->sourceGeneration;
            nominalFps_ = outcome.openInfo->fps;
            processingSequence_ = 0;
            latestFrame_.reset();
            latestSourceDescriptor_ = descriptorFor(configuration, sourceLabel);
            latestSourceDescriptor_.nominalFps = nominalFps_;
            latestSourceDescriptor_.sourceGeneration = sourceGeneration_;
            latestSourceDescriptor_.sourceSessionId =
                "capture-pipeline:" + std::to_string(requestEpoch) + ":" +
                std::to_string(sourceGeneration_);
            latestSourceLabel_ = sourceLabel;

            Event event;
            event.type = EventType::Opened;
            event.epoch = requestEpoch;
            event.sourceLabel = sourceLabel;
            event.openInfo = *outcome.openInfo;
            event.workerProcessId = session_ ? session_->workerProcessId() : 0;
            event.sourceDescriptor = latestSourceDescriptor_;
            publish(std::move(event));
        });

    if (!accepted)
    {
        Event event;
        event.type = EventType::Error;
        event.epoch = requestEpoch;
        event.sourceLabel = sourceLabel;
        event.message = QStringLiteral("Capture worker rejected Start/Open; no fallback was attempted.");
        publish(std::move(event));
        session_.reset();
        Event stopped;
        stopped.type = EventType::Stopped;
        stopped.epoch = requestEpoch;
        stopped.sourceLabel = sourceLabel;
        publish(std::move(stopped));
    }
}

void CapturePipeline::requestFrame()
{
    post([this] { requestFrameOnThread(); });
}

void CapturePipeline::acknowledgeFrame(std::uint64_t epoch, std::uint64_t sequence)
{
    post([this, epoch, sequence]
    {
        if (epoch != epoch_ || !awaitingPresentationAck_ ||
            sequence != awaitingPresentationSequence_)
            return;
        awaitingPresentationAck_ = false;
        awaitingPresentationSequence_ = 0;
    });
}

void CapturePipeline::requestFrameOnThread()
{
    if (pendingSeek_)
    {
        dispatchPendingSeek();
        return;
    }
    if (!session_ || !session_->isOpen() || session_->isBusy() ||
        readPending_ || awaitingPresentationAck_ || retirementPending_ || lockedAfterUnconfirmedShutdown_)
        return;

    const auto requestEpoch = epoch_;
    readPending_ = true;
    if (!session_->read(
        [this, requestEpoch](CaptureWorkerSession::Outcome outcome)
        {
            if (requestEpoch != epoch_)
                return;
            readPending_ = false;
            if (pendingSeek_ && !outcome.sourceLost &&
                (outcome.succeeded || outcome.endOfStream))
            {
                dispatchPendingSeek();
                return;
            }

            if (outcome.endOfStream)
            {
                playbackActive_ = false;
                if (timer_)
                    timer_->stop();
                Event event;
                event.type = EventType::EndOfStream;
                event.epoch = requestEpoch;
                event.sourceLabel = latestSourceLabel_;
                publish(std::move(event));
                return;
            }

            if (outcome.sourceLost)
            {
                pendingSeek_.reset();
                playbackActive_ = false;
                if (timer_)
                    timer_->stop();
                Event event;
                event.type = EventType::SourceLost;
                event.epoch = requestEpoch;
                event.sourceLabel = latestSourceLabel_;
                event.message = QString::fromStdString(outcome.error);
                publish(std::move(event));
                        retireCurrentSession();
                return;
            }

            if (outcome.noFrameYet)
                return;

            if (!outcome.succeeded || !outcome.frame)
            {
                pendingSeek_.reset();
                playbackActive_ = false;
                if (timer_)
                    timer_->stop();
                Event event;
                event.type = EventType::Error;
                event.epoch = requestEpoch;
                event.sourceLabel = latestSourceLabel_;
                event.message = QString::fromStdString(outcome.error.empty()
                    ? "Capture worker Read failed without a frame."
                    : outcome.error);
                publish(std::move(event));
                retireCurrentSession();
                return;
            }

            if (outcome.frame->descriptor.sourceGeneration != sourceGeneration_)
            {
                pendingSeek_.reset();
                Event event;
                event.type = EventType::Error;
                event.epoch = requestEpoch;
                event.sourceLabel = latestSourceLabel_;
                event.message = QStringLiteral("Rejected a frame from a stale worker generation.");
                publish(std::move(event));
                retireCurrentSession();
                return;
            }

            processFrame(std::move(*outcome.frame));
        }))
    {
        readPending_ = false;
        Event event;
        event.type = EventType::Error;
        event.epoch = requestEpoch;
        event.sourceLabel = latestSourceLabel_;
        event.message = QStringLiteral("Capture worker rejected Read; no fallback was attempted.");
        publish(std::move(event));
        retireCurrentSession();
    }
}

void CapturePipeline::processFrame(CaptureWorkerSession::Frame frame)
{
    try
    {
        ++processingSequence_;
        auto standardFrame = frameManager_.process(
            frame.rawFrame, latestSourceLabel_.toStdString(), processingSequence_);
        if (!standardFrame.isValid())
            throw std::runtime_error("FrameManager returned an invalid StandardFrame.");

        if (frame.descriptor.displayFrameNumber > 0)
            standardFrame.displayFrameNumber = frame.descriptor.displayFrameNumber + 1;
        else
            standardFrame.displayFrameNumber = frame.descriptor.sequence;

        latestSourceDescriptor_ = frame.sourceDescriptor;
        latestSourceDescriptor_.nominalFps = nominalFps_;
        latestSourceDescriptor_.sourceGeneration = sourceGeneration_;
        latestSourceDescriptor_.sourceSessionId =
            "capture-pipeline:" + std::to_string(epoch_) + ":" +
            std::to_string(sourceGeneration_);
        latestSourceDescriptor_.displayName = latestSourceLabel_.toStdString();
        latestFrame_ = standardFrame;
        awaitingPresentationAck_ = true;
        awaitingPresentationSequence_ = standardFrame.sequence;

        Event event;
        event.type = EventType::Frame;
        event.epoch = epoch_;
        event.sourceLabel = latestSourceLabel_;
        event.adaptorForwarding = forwardingGate_ && forwardingGate_->isActive();
        event.frame = std::move(standardFrame);
        event.sourceDescriptor = latestSourceDescriptor_;

        if (forwardingGate_ && forwardingGate_->isActive())
        {
            std::uint64_t streamSequence = 0;
            if (forwardingGate_->nextSequence(streamSequence))
            {
                framecore::StandardFrame adaptorFrame = *latestFrame_;
                forwardingGate_->stampFrame(adaptorFrame, streamSequence);
                const auto submitted = adaptorProcessor_.submitFrame(
                    adaptorFrame, latestSourceDescriptor_, latestSourceLabel_, true);
                if (submitted.succeeded())
                {
                    adaptor::NormalizedFrame normalized;
                    while (adaptorProcessor_.tryGetNext(normalized))
                        ++adaptorFramesPrepared_;
                    event.adaptorInputInfo = adaptorProcessor_.inputInfo();
                    event.adaptorStats = adaptorProcessor_.temporalStats();
                    event.adaptorFramesPrepared = adaptorFramesPrepared_;
                    event.adaptorForwarding = true;
                }
                else
                {
                    forwardingGate_->rollbackSequence(streamSequence);
                    event.message = submitted.errors.empty()
                        ? QStringLiteral("Adaptor rejected the source frame.")
                        : QString::fromStdString(submitted.errors.front());
                }
            }
            else
            {
                forwardingGate_->deactivate();
                event.message = QStringLiteral("Adaptor sequence exhausted; forwarding paused.");
            }
        }
        event.adaptorForwarding = forwardingGate_ && forwardingGate_->isActive();
        event.adaptorFramesPrepared = adaptorFramesPrepared_;
        publish(std::move(event));
    }
    catch (const std::exception& error)
    {
        Event event;
        event.type = EventType::Error;
        event.epoch = epoch_;
        event.sourceLabel = latestSourceLabel_;
        event.message = QString::fromLocal8Bit(error.what());
        publish(std::move(event));
        retireCurrentSession();
    }
}

void CapturePipeline::startPlayback(int intervalMilliseconds)
{
    post([this, intervalMilliseconds]
    {
        if (!session_ || !session_->isOpen() || !timer_ ||
            lockedAfterUnconfirmedShutdown_ || shutdownRequested_)
            return;
        playbackActive_ = true;
        timer_->setInterval(std::clamp(intervalMilliseconds, 1, 1000));
        if (!timer_->isActive())
            timer_->start();
        requestFrameOnThread();
    });
}

void CapturePipeline::pausePlayback()
{
    post([this]
    {
        playbackActive_ = false;
        if (timer_)
            timer_->stop();
    });
}

void CapturePipeline::seek(
    std::uint64_t targetNanoseconds,
    std::uint64_t rangeStartNanoseconds,
    std::uint64_t rangeEndNanoseconds,
    bool readAfter)
{
    post([this, targetNanoseconds, rangeStartNanoseconds,
          rangeEndNanoseconds, readAfter]
    {
        if (!session_ || !session_->isOpen() ||
            retirementPending_ || lockedAfterUnconfirmedShutdown_)
            return;
        awaitingPresentationAck_ = false;
        awaitingPresentationSequence_ = 0;
        pendingSeek_ = PendingSeek{
            targetNanoseconds, rangeStartNanoseconds, rangeEndNanoseconds, readAfter};
        dispatchPendingSeek();
    });
}

void CapturePipeline::dispatchPendingSeek()
{
    if (!pendingSeek_ || !session_ || !session_->isOpen() ||
        session_->isBusy() || readPending_ || retirementPending_ ||
        lockedAfterUnconfirmedShutdown_)
        return;

    const PendingSeek request = *pendingSeek_;
    pendingSeek_.reset();
    const auto requestEpoch = epoch_;
    if (!session_->seek(request.targetNanoseconds,
        request.rangeStartNanoseconds, request.rangeEndNanoseconds,
        [this, requestEpoch, request](CaptureWorkerSession::Outcome outcome)
        {
            if (requestEpoch != epoch_)
                return;
            if (!outcome.succeeded)
            {
                pendingSeek_.reset();
                Event event;
                event.type = EventType::Error;
                event.epoch = requestEpoch;
                event.sourceLabel = latestSourceLabel_;
                event.message = QString::fromStdString(outcome.error.empty()
                    ? "Capture worker Seek failed."
                    : outcome.error);
                publish(std::move(event));
                return;
            }

            if (pendingSeek_)
            {
                dispatchPendingSeek();
                return;
            }

            Event event;
            event.type = EventType::SeekCompleted;
            event.epoch = requestEpoch;
            event.sourceLabel = latestSourceLabel_;
            event.seekTargetNanoseconds = request.targetNanoseconds;
            event.seekRangeStartNanoseconds = request.rangeStartNanoseconds;
            event.seekRangeEndNanoseconds = request.rangeEndNanoseconds;
            publish(std::move(event));
            if (request.readAfter)
                requestFrameOnThread();
        }))
    {
        Event event;
        event.type = EventType::Error;
        event.epoch = requestEpoch;
        event.sourceLabel = latestSourceLabel_;
        event.message = QStringLiteral("Capture worker rejected Seek.");
        publish(std::move(event));
    }
}

void CapturePipeline::setAdaptorActive(bool active)
{
    post([this, active]
    {
        if (!forwardingGate_)
            return;
        if (active)
        {
            if (lockedAfterUnconfirmedShutdown_)
                return;
            if (latestFrame_)
            {
                if (!forwardingGate_->isActive())
                    forwardingGate_->activate();
                if (forwardingGate_->isActive())
                    submitLatestFrameToAdaptor();
            }
        }
        else
        {
            forwardingGate_->deactivate();
        }

        Event event;
        event.type = EventType::AdaptorUpdated;
        event.epoch = epoch_;
        event.sourceLabel = latestSourceLabel_;
        event.adaptorForwarding = forwardingGate_->isActive();
        event.adaptorFramesPrepared = adaptorFramesPrepared_;
        if (adaptorProcessor_.hasInputFrame())
        {
            event.adaptorInputInfo = adaptorProcessor_.inputInfo();
            event.adaptorStats = adaptorProcessor_.temporalStats();
        }
        publish(std::move(event));
    });
}

void CapturePipeline::submitLatestFrameToAdaptor()
{
    if (!latestFrame_ || !forwardingGate_ || !forwardingGate_->isActive())
        return;
    std::uint64_t streamSequence = 0;
    if (!forwardingGate_->nextSequence(streamSequence))
        return;

    framecore::StandardFrame frame = *latestFrame_;
    forwardingGate_->stampFrame(frame, streamSequence);
    const auto result = adaptorProcessor_.submitFrame(
        frame, latestSourceDescriptor_, latestSourceLabel_, true);
    if (!result.succeeded())
    {
        forwardingGate_->rollbackSequence(streamSequence);
        Event event;
        event.type = EventType::Error;
        event.epoch = epoch_;
        event.sourceLabel = latestSourceLabel_;
        event.message = result.errors.empty()
            ? QStringLiteral("Adaptor rejected the latest source frame.")
            : QString::fromStdString(result.errors.front());
        publish(std::move(event));
        return;
    }

    adaptor::NormalizedFrame normalized;
    while (adaptorProcessor_.tryGetNext(normalized))
        ++adaptorFramesPrepared_;

    Event event;
    event.type = EventType::AdaptorUpdated;
    event.epoch = epoch_;
    event.sourceLabel = latestSourceLabel_;
    event.adaptorForwarding = true;
    event.adaptorFramesPrepared = adaptorFramesPrepared_;
    event.adaptorInputInfo = adaptorProcessor_.inputInfo();
    event.adaptorStats = adaptorProcessor_.temporalStats();
    publish(std::move(event));
}

void CapturePipeline::resetAdaptor()
{
    post([this]
    {
        if (!forwardingGate_)
            return;
        const bool wasActive = forwardingGate_->isActive();
        adaptorProcessor_.disconnectSource();
        adaptorFramesPrepared_ = 0;
        forwardingGate_->resetSequence();
        if (wasActive && latestFrame_)
            submitLatestFrameToAdaptor();

        Event event;
        event.type = EventType::AdaptorUpdated;
        event.epoch = epoch_;
        event.sourceLabel = latestSourceLabel_;
        event.adaptorForwarding = forwardingGate_->isActive();
        event.adaptorFramesPrepared = adaptorFramesPrepared_;
        if (adaptorProcessor_.hasInputFrame())
        {
            event.adaptorInputInfo = adaptorProcessor_.inputInfo();
            event.adaptorStats = adaptorProcessor_.temporalStats();
        }
        publish(std::move(event));
    });
}

std::uint64_t CapturePipeline::stop()
{
    const auto requestEpoch = requestedEpoch_.fetch_add(1) + 1;
    post([this, requestEpoch] { stopOnThread(false, requestEpoch); });
    return requestEpoch;
}

std::uint64_t CapturePipeline::shutdown()
{
    const auto requestEpoch = requestedEpoch_.fetch_add(1) + 1;
    post([this, requestEpoch] { stopOnThread(true, requestEpoch); });
    return requestEpoch;
}

void CapturePipeline::stopOnThread(bool shuttingDown, std::uint64_t requestEpoch)
{
    epoch_ = requestEpoch;
    pendingOpen_.reset();
    pendingSeek_.reset();
    awaitingPresentationAck_ = false;
    awaitingPresentationSequence_ = 0;
    latestFrame_.reset();
    latestSourceDescriptor_ = {};
    latestSourceLabel_.clear();
    playbackActive_ = false;
    readPending_ = false;
    shutdownRequested_ = shutdownRequested_ || shuttingDown;
    if (timer_)
        timer_->stop();

    if (retirementPending_)
        return;
    if (!session_)
    {
        Event event;
        event.type = shutdownRequested_ ? EventType::ShutdownComplete : EventType::Stopped;
        event.epoch = epoch_;
        publish(std::move(event));
        return;
    }
    retireCurrentSession();
}

void CapturePipeline::retireCurrentSession()
{
    playbackActive_ = false;
    if (timer_)
        timer_->stop();
    if (!session_ || retirementPending_ || lockedAfterUnconfirmedShutdown_)
        return;

    retirementPending_ = true;
    if (!session_->shutdown(
        [this](CaptureWorkerSession::Outcome outcome)
        {
            QMetaObject::invokeMethod(this,
                [this, outcome = std::move(outcome)]() mutable
                {
                    completeRetirement(std::move(outcome));
                },
                Qt::QueuedConnection);
        }))
    {
        retirementPending_ = false;
        lockedAfterUnconfirmedShutdown_ = true;
        pendingOpen_.reset();
        Event event;
        event.type = EventType::ShutdownFailed;
        event.epoch = epoch_;
        event.sourceLabel = latestSourceLabel_;
        event.message = QStringLiteral("Capture worker rejected shutdown; the session remains retained and source access is locked.");
        event.adaptorForwarding = forwardingGate_ && forwardingGate_->isActive();
        event.adaptorFramesPrepared = adaptorFramesPrepared_;
        publish(std::move(event));
    }
}

void CapturePipeline::completeRetirement(CaptureWorkerSession::Outcome outcome)
{
    retirementPending_ = false;
    if (!outcome.succeeded)
    {
        lockedAfterUnconfirmedShutdown_ = true;
        Event event;
        event.type = EventType::ShutdownFailed;
        event.epoch = epoch_;
        event.sourceLabel = latestSourceLabel_;
        event.message = QString::fromStdString(outcome.error.empty()
            ? "Capture worker termination was not confirmed; session state is retained."
            : outcome.error);
        event.adaptorForwarding = forwardingGate_ && forwardingGate_->isActive();
        event.adaptorFramesPrepared = adaptorFramesPrepared_;
        publish(std::move(event));
        pendingOpen_.reset();
        return;
    }

    session_.reset();
    sourceGeneration_ = 0;
    nominalFps_ = 0.0;
    awaitingPresentationAck_ = false;
    awaitingPresentationSequence_ = 0;
    latestFrame_.reset();
    latestSourceDescriptor_ = {};
    latestSourceLabel_.clear();

    if (pendingOpen_ && !shutdownRequested_)
    {
        beginPendingOpen();
        return;
    }

    Event event;
    event.type = shutdownRequested_ ? EventType::ShutdownComplete : EventType::Stopped;
    event.epoch = epoch_;
    publish(std::move(event));
}

} // namespace inputsource

#endif // _WIN32
