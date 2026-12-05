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

class CaptureWorkerSession : public QObject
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
        framecore::SourceDescriptor sourceDescriptor;
    };

    struct Outcome final
    {
        bool succeeded = false;
        bool noFrameYet = false;
        bool endOfStream = false;
        bool sourceLost = false;
        std::string error;
        std::optional<OpenInfo> openInfo;
        std::optional<Frame> frame;
        std::optional<captureipc::DiagnosticSnapshot> diagnosticsSnapshot;
        std::optional<captureipc::DiagnosticSnapshot> parentDiagnosticsSnapshot;
    };

    using Completion = std::function<void(Outcome)>;

    explicit CaptureWorkerSession(QObject* parent = nullptr, bool diagnosticsEnabled = false);
    ~CaptureWorkerSession() override;

    CaptureWorkerSession(const CaptureWorkerSession&) = delete;
    CaptureWorkerSession& operator=(const CaptureWorkerSession&) = delete;

    virtual bool startAndOpen(const QString& filePath, Completion completion);
    virtual bool startAndOpen(captureipc::SourceConfiguration configuration, Completion completion);
    virtual bool close(Completion completion);
    virtual bool read(Completion completion);
    virtual bool requestDiagnostics(std::uint64_t afterCursor, Completion completion);
    virtual bool requestDiagnostics(std::uint64_t workerAfterCursor, std::uint64_t parentAfterCursor, Completion completion);
    virtual bool seek(std::uint64_t targetNanoseconds,
              std::uint64_t rangeStartNanoseconds,
              std::uint64_t rangeEndNanoseconds,
              Completion completion);
    virtual bool shutdown(Completion completion = {});

    virtual bool isBusy() const noexcept;
    virtual bool isOpen() const noexcept;
    std::optional<OpenInfo> openInfo() const noexcept;
    DWORD workerProcessId() const noexcept;
    std::optional<captureipc::SourceConfiguration> sourceConfiguration() const;

private:
    void finish(Completion completion, Outcome outcome);
    void continueShutdown();
    void finishShutdown();

    std::unique_ptr<captureipc::CaptureProcessAsyncController> controller_;
    std::optional<OpenInfo> openInfo_;
    std::optional<captureipc::SourceConfiguration> configuration_;
    Completion shutdownCompletion_;
    bool shutdownRequested_ = false;
    bool closeAttempted_ = false;
    bool diagnosticsEnabled_ = false;
    std::optional<captureipc::DiagnosticSnapshot> shutdownDiagnostics_;
    std::optional<captureipc::DiagnosticSnapshot> parentShutdownDiagnostics_;
    std::string shutdownError_;
};

using RecordedWorkerSession = CaptureWorkerSession;

} // namespace inputsource

#endif // _WIN32
