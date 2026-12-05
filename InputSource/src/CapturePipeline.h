#pragma once

#ifdef _WIN32

#include "Adaptor/AdaptorProcessor.h"
#include "AdaptorForwardingGate.h"
#include "Adaptor/InputFrameInfo.h"
#include "Adaptor/TemporalController.h"
#include "FrameManager.h"
#include "RecordedWorkerSession.h"

#include <QObject>
#include <QTimer>
#include <QPointer>
#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace inputsource
{

class CapturePipeline final : public QObject
{
public:
    enum class EventType
    {
        Opened,
        SeekCompleted,
        Frame,
        EndOfStream,
        SourceLost,
        Error,
        Stopped,
        ShutdownComplete,
        ShutdownFailed,
        AdaptorUpdated
    };

    struct Event final
    {
        EventType type = EventType::Error;
        std::uint64_t epoch = 0;
        std::uint32_t workerProcessId = 0;
        QString sourceLabel;
        QString message;
        CaptureWorkerSession::OpenInfo openInfo;
        std::uint64_t seekTargetNanoseconds = 0;
        std::uint64_t seekRangeStartNanoseconds = 0;
        std::uint64_t seekRangeEndNanoseconds = 0;
        std::optional<framecore::StandardFrame> frame;
        framecore::SourceDescriptor sourceDescriptor;
        std::optional<adaptor::InputFrameInfo> adaptorInputInfo;
        adaptor::TemporalController::Stats adaptorStats;
        std::uint64_t adaptorFramesPrepared = 0;
        bool adaptorForwarding = false;
        QString diagnosticsReportPath;
        QString diagnosticsReportError;
        std::shared_ptr<const framecore::diagnostics::Snapshot> workerDiagnosticsSnapshot;
        std::shared_ptr<const framecore::diagnostics::Snapshot> parentDiagnosticsSnapshot;
        std::shared_ptr<const framecore::diagnostics::Snapshot> pipelineDiagnosticsSnapshot;
    };

    using EventHandler = std::function<void(Event)>;
    using SessionFactory = std::function<std::unique_ptr<CaptureWorkerSession>()>;

    CapturePipeline(QObject* presentationContext, EventHandler handler,
                    SessionFactory sessionFactory = {});
    ~CapturePipeline() override;

    CapturePipeline(const CapturePipeline&) = delete;
    CapturePipeline& operator=(const CapturePipeline&) = delete;

    // Call once after moving this object to its dedicated QThread.
    void initialize();
    std::uint64_t open(captureipc::SourceConfiguration configuration, QString sourceLabel);
    void requestFrame();
    void acknowledgeFrame(std::uint64_t epoch, std::uint64_t sequence);
    void startPlayback(int intervalMilliseconds);
    void pausePlayback();
    void seek(std::uint64_t targetNanoseconds,
              std::uint64_t rangeStartNanoseconds,
              std::uint64_t rangeEndNanoseconds,
              bool readAfter);
    void setAdaptorActive(bool active);
    void resetAdaptor();
    std::uint64_t stop();
    std::uint64_t shutdown();

private:
    struct PendingSeek final
    {
        std::uint64_t targetNanoseconds = 0;
        std::uint64_t rangeStartNanoseconds = 0;
        std::uint64_t rangeEndNanoseconds = 0;
        bool readAfter = true;
    };

    struct PendingOpen final
    {
        captureipc::SourceConfiguration configuration;
        QString sourceLabel;
        std::uint64_t epoch = 0;
    };

    void post(std::function<void()> operation);
    void publish(Event event);
    void openOnThread(captureipc::SourceConfiguration configuration, QString sourceLabel,
                      std::uint64_t requestEpoch);
    void beginPendingOpen();
    void retireCurrentSession();
    void requestFrameOnThread();
    void dispatchPendingSeek();
    void processFrame(CaptureWorkerSession::Frame frame);
    void submitLatestFrameToAdaptor();
    void stopOnThread(bool shuttingDown, std::uint64_t requestEpoch);
    void completeRetirement(CaptureWorkerSession::Outcome outcome);
    void attachPendingDiagnosticsReport(Event& event);

    QPointer<QObject> presentationContext_;
    EventHandler eventHandler_;
    SessionFactory sessionFactory_;
    std::unique_ptr<CaptureWorkerSession> session_;
    std::unique_ptr<QTimer> timer_;
    framecore::FrameManager frameManager_;
    adaptor::AdaptorProcessor adaptorProcessor_;
    std::unique_ptr<AdaptorForwardingGate> forwardingGate_;
    std::optional<framecore::StandardFrame> latestFrame_;
    framecore::SourceDescriptor latestSourceDescriptor_;
    QString latestSourceLabel_;
    std::optional<PendingOpen> pendingOpen_;
    std::optional<PendingSeek> pendingSeek_;
    QString pendingDiagnosticsReportPath_;
    QString pendingDiagnosticsReportError_;
    std::shared_ptr<const framecore::diagnostics::Snapshot> pendingWorkerDiagnosticsSnapshot_;
    std::shared_ptr<const framecore::diagnostics::Snapshot> pendingParentDiagnosticsSnapshot_;
    std::shared_ptr<const framecore::diagnostics::Snapshot> pendingPipelineDiagnosticsSnapshot_;
    std::shared_ptr<framecore::diagnostics::Collector> pipelineDiagnostics_;
    bool diagnosticsEnabled_ = false;
    std::atomic<std::uint64_t> requestedEpoch_{0};
    std::uint64_t epoch_ = 0;
    std::uint64_t sourceGeneration_ = 0;
    double nominalFps_ = 0.0;
    std::uint64_t processingSequence_ = 0;
    std::uint64_t adaptorFramesPrepared_ = 0;
    bool initialized_ = false;
    bool readPending_ = false;
    bool awaitingPresentationAck_ = false;
    std::uint64_t awaitingPresentationSequence_ = 0;
    bool playbackActive_ = false;
    bool retirementPending_ = false;
    bool shutdownRequested_ = false;
    bool lockedAfterUnconfirmedShutdown_ = false;
};

} // namespace inputsource

#endif // _WIN32
