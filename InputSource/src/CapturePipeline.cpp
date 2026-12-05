#include "CapturePipeline.h"

#ifdef _WIN32

#include "AdaptorForwardingGate.h"
#include "Diagnostics.h"

#include <QMetaObject>
#include <QTimer>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

namespace inputsource
{
namespace
{

struct DiagnosticsReportResult final
{
    QString path;
    QString error;
};

bool hasDiagnosticsData(const framecore::diagnostics::Snapshot& snapshot)
{
    if (snapshot.recordCount != 0 || snapshot.droppedRecordCount != 0)
        return true;
    for (const auto& aggregate : snapshot.aggregates)
        if (aggregate.count != 0) return true;
    for (const auto& aggregate : snapshot.stageAggregates)
        if (aggregate.count != 0) return true;
    return false;
}

QJsonObject diagnosticsSnapshotJson(const framecore::diagnostics::Snapshot& snapshot)
{
    QJsonObject result;
    result.insert(QStringLiteral("complete"), snapshot.complete);
    result.insert(QStringLiteral("nextCursor"), QString::number(static_cast<qulonglong>(snapshot.nextCursor)));
    result.insert(QStringLiteral("droppedRecordCount"), QString::number(static_cast<qulonglong>(snapshot.droppedRecordCount)));
    result.insert(QStringLiteral("recordCount"), static_cast<int>(snapshot.recordCount));
    QJsonArray operations;
    for (std::size_t i = 0; i < snapshot.aggregates.size(); ++i)
    {
        const auto& aggregate = snapshot.aggregates[i];
        QJsonObject item;
        item.insert(QStringLiteral("operation"), static_cast<int>(i));
        item.insert(QStringLiteral("count"), QString::number(static_cast<qulonglong>(aggregate.count)));
        item.insert(QStringLiteral("lastDurationTicks"), QString::number(static_cast<qulonglong>(aggregate.lastDurationTicks)));
        item.insert(QStringLiteral("maximumDurationTicks"), QString::number(static_cast<qulonglong>(aggregate.maximumDurationTicks)));
        QJsonArray outcomes;
        for (const auto count : aggregate.outcomes)
            outcomes.append(QString::number(static_cast<qulonglong>(count)));
        item.insert(QStringLiteral("outcomes"), outcomes);
        operations.append(item);
    }
    result.insert(QStringLiteral("operationAggregates"), operations);
    QJsonArray stages;
    for (std::size_t i = 0; i < snapshot.stageAggregates.size(); ++i)
    {
        const auto& aggregate = snapshot.stageAggregates[i];
        QJsonObject item;
        item.insert(QStringLiteral("stage"), static_cast<int>(i));
        item.insert(QStringLiteral("count"), QString::number(static_cast<qulonglong>(aggregate.count)));
        item.insert(QStringLiteral("lastDurationTicks"), QString::number(static_cast<qulonglong>(aggregate.lastDurationTicks)));
        item.insert(QStringLiteral("maximumDurationTicks"), QString::number(static_cast<qulonglong>(aggregate.maximumDurationTicks)));
        QJsonArray outcomes;
        for (const auto count : aggregate.outcomes)
            outcomes.append(QString::number(static_cast<qulonglong>(count)));
        item.insert(QStringLiteral("outcomes"), outcomes);
        stages.append(item);
    }
    result.insert(QStringLiteral("stageAggregates"), stages);
    QJsonArray records;
    for (std::size_t i = 0; i < snapshot.recordCount; ++i)
    {
        const auto& record = snapshot.records[i];
        QJsonObject item;
        item.insert(QStringLiteral("cursor"), QString::number(static_cast<qulonglong>(record.cursor)));
        item.insert(QStringLiteral("operationId"), QString::number(static_cast<qulonglong>(record.operationId)));
        item.insert(QStringLiteral("requestId"), QString::number(static_cast<qulonglong>(record.requestId)));
        item.insert(QStringLiteral("sourceGeneration"), QString::number(static_cast<qulonglong>(record.sourceGeneration)));
        item.insert(QStringLiteral("backend"), static_cast<int>(record.backend));
        item.insert(QStringLiteral("operation"), static_cast<int>(record.operation));
        item.insert(QStringLiteral("stage"), static_cast<int>(record.stage));
        item.insert(QStringLiteral("outcome"), static_cast<int>(record.outcome));
        item.insert(QStringLiteral("cancellation"), static_cast<int>(record.cancellation));
        item.insert(QStringLiteral("startTicks"), QString::number(static_cast<qulonglong>(record.startTicks)));
        item.insert(QStringLiteral("endTicks"), QString::number(static_cast<qulonglong>(record.endTicks)));
        item.insert(QStringLiteral("qpcFrequency"), QString::number(static_cast<qulonglong>(record.qpcFrequency)));
        item.insert(QStringLiteral("clockDomain"), static_cast<int>(record.clockDomain));
        item.insert(QStringLiteral("nativeStatus"), QString::number(static_cast<qlonglong>(record.nativeStatus)));
        records.append(item);
    }
    result.insert(QStringLiteral("records"), records);
    return result;
}

DiagnosticsReportResult writeDiagnosticsReport(
    const std::shared_ptr<const framecore::diagnostics::Snapshot>& worker,
    const std::shared_ptr<const framecore::diagnostics::Snapshot>& parent,
    const std::shared_ptr<const framecore::diagnostics::Snapshot>& pipeline,
    std::uint64_t epoch,
    const QString& existingPath = {})
{
    const bool workerHasData = worker && hasDiagnosticsData(*worker);
    const bool parentHasData = parent && hasDiagnosticsData(*parent);
    const bool pipelineHasData = pipeline && hasDiagnosticsData(*pipeline);
    if (!workerHasData && !parentHasData && !pipelineHasData)
        return {};

    QJsonObject report;
    report.insert(QStringLiteral("schemaVersion"), 1);
    report.insert(QStringLiteral("epoch"), QString::number(static_cast<qulonglong>(epoch)));
    report.insert(QStringLiteral("workerSnapshotAvailable"), static_cast<bool>(worker));
    report.insert(QStringLiteral("parentSnapshotAvailable"), static_cast<bool>(parent));
    report.insert(QStringLiteral("pipelineSnapshotAvailable"), static_cast<bool>(pipeline));
    report.insert(QStringLiteral("worker"), worker ? QJsonValue(diagnosticsSnapshotJson(*worker)) : QJsonValue(QJsonValue::Null));
    report.insert(QStringLiteral("parent"), parent ? QJsonValue(diagnosticsSnapshotJson(*parent)) : QJsonValue(QJsonValue::Null));
    report.insert(QStringLiteral("pipeline"), pipeline ? QJsonValue(diagnosticsSnapshotJson(*pipeline)) : QJsonValue(QJsonValue::Null));
    const QByteArray bytes = QJsonDocument(report).toJson(QJsonDocument::Compact);
    constexpr qsizetype MaximumReportBytes = 160 * 1024;
    if (bytes.size() > MaximumReportBytes)
        return {{}, QStringLiteral("Diagnostics report exceeded the 160 KiB report limit.")};

    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (appData.isEmpty())
        return {{}, QStringLiteral("Application-local diagnostics directory is unavailable.")};
    const QString directory = QDir(appData).filePath(QStringLiteral("diagnostics"));
    if (!QDir().mkpath(directory))
        return {{}, QStringLiteral("Could not create the local diagnostics directory.")};
    const QString path = existingPath.isEmpty() ? QDir(directory).filePath(
        QStringLiteral("capture-diagnostics-%1.json").arg(static_cast<qulonglong>(epoch))) : existingPath;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return {{}, QStringLiteral("Could not atomically write the local diagnostics report.")};
    return {path, {}};
}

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
        descriptor.sourceId = configuration.webcamSymbolicLinkUtf8;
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
    diagnosticsEnabled_ = qEnvironmentVariable("ROD_CAPTURE_DIAGNOSTICS") == QStringLiteral("1");
    if (diagnosticsEnabled_)
        pipelineDiagnostics_ = std::make_shared<framecore::diagnostics::Collector>();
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
    const QString reportPath = event.diagnosticsReportPath;
    const auto workerSnapshot = event.workerDiagnosticsSnapshot;
    const auto parentSnapshot = event.parentDiagnosticsSnapshot;
    const auto pipelineDiagnostics = pipelineDiagnostics_;
    const bool diagnosticsEnabled = diagnosticsEnabled_;
    const std::uint64_t reportEpoch = event.epoch;
    QMetaObject::invokeMethod(context.data(),
        [context, handler, event = std::move(event), reportPath, workerSnapshot,
         parentSnapshot, pipelineDiagnostics, diagnosticsEnabled, reportEpoch]() mutable
        {
            const bool delivered = !context.isNull() && static_cast<bool>(handler);
            if (delivered)
                handler(std::move(event));
            if (delivered && diagnosticsEnabled && pipelineDiagnostics && !reportPath.isEmpty())
            {
                framecore::diagnostics::recordInstant(pipelineDiagnostics.get(),
                    framecore::diagnostics::Backend::Unknown,
                    framecore::diagnostics::Operation::Shutdown,
                    framecore::diagnostics::Stage::GuiCompletion,
                    reportEpoch, 0, framecore::diagnostics::Outcome::Completed);
                auto pipelineSnapshot = std::make_shared<const framecore::diagnostics::Snapshot>(
                    pipelineDiagnostics->snapshot());
                static_cast<void>(writeDiagnosticsReport(workerSnapshot, parentSnapshot,
                    pipelineSnapshot, reportEpoch, reportPath));
            }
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
    if (diagnosticsEnabled_)
        pipelineDiagnostics_ = std::make_shared<framecore::diagnostics::Collector>();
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
                attachPendingDiagnosticsReport(event);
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
            attachPendingDiagnosticsReport(event);
            publish(std::move(event));
        });

    if (!accepted)
    {
        Event event;
        event.type = EventType::Error;
        event.epoch = requestEpoch;
        event.sourceLabel = sourceLabel;
        event.message = QStringLiteral("Capture worker rejected Start/Open; no fallback was attempted.");
        attachPendingDiagnosticsReport(event);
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
    if (diagnosticsEnabled_ && pipelineDiagnostics_)
        framecore::diagnostics::recordInstant(pipelineDiagnostics_.get(),
            framecore::diagnostics::Backend::Unknown, framecore::diagnostics::Operation::Shutdown,
            framecore::diagnostics::Stage::StopIntentAccepted, requestEpoch, sourceGeneration_,
            framecore::diagnostics::Outcome::Completed);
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
    if (diagnosticsEnabled_ && pipelineDiagnostics_)
        framecore::diagnostics::recordInstant(pipelineDiagnostics_.get(),
            framecore::diagnostics::Backend::Unknown, framecore::diagnostics::Operation::Shutdown,
            framecore::diagnostics::Stage::SourceRetirementRequested, epoch_, sourceGeneration_,
            framecore::diagnostics::Outcome::Completed);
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
    const auto workerSnapshot = outcome.workerDiagnosticsSnapshot
        ? std::make_shared<const framecore::diagnostics::Snapshot>(*outcome.workerDiagnosticsSnapshot)
        : std::shared_ptr<const framecore::diagnostics::Snapshot>{};
    const auto parentSnapshot = outcome.parentDiagnosticsSnapshot
        ? std::make_shared<const framecore::diagnostics::Snapshot>(*outcome.parentDiagnosticsSnapshot)
        : std::shared_ptr<const framecore::diagnostics::Snapshot>{};

    if (!outcome.succeeded)
    {
        auto pipelineSnapshot = pipelineDiagnostics_
            ? std::make_shared<const framecore::diagnostics::Snapshot>(pipelineDiagnostics_->snapshot())
            : std::shared_ptr<const framecore::diagnostics::Snapshot>{};
        const auto report = writeDiagnosticsReport(workerSnapshot, parentSnapshot,
            pipelineSnapshot, epoch_);
        pendingDiagnosticsReportPath_ = report.path;
        pendingDiagnosticsReportError_ = report.error;
        pendingWorkerDiagnosticsSnapshot_ = workerSnapshot;
        pendingParentDiagnosticsSnapshot_ = parentSnapshot;
        pendingPipelineDiagnosticsSnapshot_ = pipelineSnapshot;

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
        attachPendingDiagnosticsReport(event);
        publish(std::move(event));
        pendingOpen_.reset();
        return;
    }

    const auto retiredGeneration = sourceGeneration_;
    session_.reset();
    if (diagnosticsEnabled_ && pipelineDiagnostics_)
        framecore::diagnostics::recordInstant(pipelineDiagnostics_.get(),
            framecore::diagnostics::Backend::Unknown, framecore::diagnostics::Operation::Shutdown,
            framecore::diagnostics::Stage::PipelineRetirementComplete, epoch_, retiredGeneration,
            framecore::diagnostics::Outcome::Completed);
    sourceGeneration_ = 0;
    nominalFps_ = 0.0;
    awaitingPresentationAck_ = false;
    awaitingPresentationSequence_ = 0;
    latestFrame_.reset();
    latestSourceDescriptor_ = {};
    latestSourceLabel_.clear();

    auto pipelineSnapshot = pipelineDiagnostics_
        ? std::make_shared<const framecore::diagnostics::Snapshot>(pipelineDiagnostics_->snapshot())
        : std::shared_ptr<const framecore::diagnostics::Snapshot>{};
    const auto report = writeDiagnosticsReport(workerSnapshot, parentSnapshot,
        pipelineSnapshot, epoch_);
    pendingDiagnosticsReportPath_ = report.path;
    pendingDiagnosticsReportError_ = report.error;
    pendingWorkerDiagnosticsSnapshot_ = workerSnapshot;
    pendingParentDiagnosticsSnapshot_ = parentSnapshot;
    pendingPipelineDiagnosticsSnapshot_ = pipelineSnapshot;

    if (pendingOpen_ && !shutdownRequested_)
    {
        beginPendingOpen();
        return;
    }

    Event event;
    event.type = shutdownRequested_ ? EventType::ShutdownComplete : EventType::Stopped;
    event.epoch = epoch_;
    attachPendingDiagnosticsReport(event);
    publish(std::move(event));
}

void CapturePipeline::attachPendingDiagnosticsReport(Event& event)
{
    event.diagnosticsReportPath = std::move(pendingDiagnosticsReportPath_);
    event.diagnosticsReportError = std::move(pendingDiagnosticsReportError_);
    event.workerDiagnosticsSnapshot = std::move(pendingWorkerDiagnosticsSnapshot_);
    event.parentDiagnosticsSnapshot = std::move(pendingParentDiagnosticsSnapshot_);
    event.pipelineDiagnosticsSnapshot = std::move(pendingPipelineDiagnosticsSnapshot_);
    if (!event.diagnosticsReportPath.isEmpty())
    {
        if (!event.message.isEmpty()) event.message += QStringLiteral(" ");
        event.message += QStringLiteral("Diagnostics report: ") + event.diagnosticsReportPath;
    }
    else if (!event.diagnosticsReportError.isEmpty())
    {
        if (!event.message.isEmpty()) event.message += QStringLiteral(" ");
        event.message += QStringLiteral("Diagnostics report unavailable: ") + event.diagnosticsReportError;
    }
    pendingDiagnosticsReportPath_.clear();
    pendingDiagnosticsReportError_.clear();
}

} // namespace inputsource

#endif // _WIN32
