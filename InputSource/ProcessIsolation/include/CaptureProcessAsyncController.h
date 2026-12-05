#pragma once
#ifdef _WIN32

#include "CaptureProcessSupervisor.h"

#include <QObject>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace captureipc
{
class CaptureProcessAsyncController final : public QObject
{
public:
    enum class Operation { Start, Open, Read, Seek, Close, DiagnosticsSnapshot, Shutdown };
    enum class Status { Succeeded, NoFrameYet, EndOfStream, SourceLost, Failed };
    enum class State { NotStarted, Starting, Running, Failed, Unreaped, Stopped };

    struct Options final
    {
        std::size_t maximumPayloadBytes =
            static_cast<std::size_t>(256ULL * 1024ULL * 1024ULL) + FrameDescriptorWireSize;
        std::uint32_t maximumWidth = 8192;
        std::uint32_t maximumHeight = 8192;
        std::uint64_t maximumFrameBytes = 256ULL * 1024ULL * 1024ULL;
        std::chrono::milliseconds startupTimeout{5000};
        std::chrono::milliseconds requestTimeout{10000};
        std::chrono::milliseconds gracefulShutdownTimeout{5000};
        std::chrono::milliseconds terminationTimeout{5000};
        bool diagnosticsEnabled = false;
    };

    struct SourceMetadata final { std::uint32_t width=0,height=0; std::uint64_t frameCount=0,fpsMicro=0,durationNanoseconds=0,sourceGeneration=0; };

    struct Frame final
    {
        FrameDescriptor descriptor;
        std::vector<std::byte> wirePayload;

        std::span<const std::byte> pixelBytes() const noexcept
        {
            if (wirePayload.size() < FrameDescriptorWireSize)
                return {};
            return std::span<const std::byte>(wirePayload).subspan(FrameDescriptorWireSize);
        }
    };

    struct Result final
    {
        Operation operation = Operation::Start;
        Status status = Status::Failed;
        std::string error;
        std::optional<Frame> frame;
        std::optional<SourceMetadata> sourceMetadata;
        CaptureProcessSupervisorState workerState = CaptureProcessSupervisorState::NotStarted;
        bool hasWorkerState = false;
        bool protocolViolation = false;
        std::optional<DiagnosticSnapshot> workerDiagnostics;
        std::optional<DiagnosticSnapshot> parentDiagnostics;
    };

    using Completion = std::function<void(Result)>;

    explicit CaptureProcessAsyncController(QObject* parent = nullptr);
    CaptureProcessAsyncController(Options options, QObject* parent = nullptr);
    ~CaptureProcessAsyncController() override;

    CaptureProcessAsyncController(const CaptureProcessAsyncController&) = delete;
    CaptureProcessAsyncController& operator=(const CaptureProcessAsyncController&) = delete;

    // All public methods and completions belong to the controller's QObject thread.
    // false means the request was rejected synchronously (busy, wrong thread, or invalid state).
    bool start(std::wstring workerExecutablePath, std::wstring workingDirectory,
               Completion completion);
    bool open(SourceConfiguration configuration, Completion completion);
    bool read(Completion completion);
    bool seek(std::uint64_t targetNanoseconds, std::uint64_t rangeStartNanoseconds,
              std::uint64_t rangeEndNanoseconds, Completion completion);
    bool close(Completion completion);
    bool requestDiagnostics(std::uint64_t afterCursor, Completion completion);
    bool requestDiagnostics(std::uint64_t workerAfterCursor, std::uint64_t parentAfterCursor, Completion completion);
    bool shutdown(Completion completion);

    bool isBusy() const noexcept;
    State state() const noexcept;
    bool sourceOpen() const noexcept;
    std::optional<SourceMetadata> sourceMetadata() const noexcept;
    DWORD workerProcessId() const noexcept;

private:
    using Task = std::function<void(Result&)>;

    bool enqueue(Operation operation, Task task, Completion completion);
    bool onOwnerThread() const noexcept;
    void applyResult(const Result& result) noexcept;

    Options options_;
    std::shared_ptr<CaptureProcessSupervisor> supervisor_;
    State state_ = State::NotStarted;
    bool sourceOpen_ = false;
    std::optional<SourceMetadata> sourceMetadata_;
    std::uint64_t activeSourceGeneration_ = 0;
    std::uint64_t lastSourceGeneration_ = 0;
    std::uint64_t lastSequence_ = 0;
    class RunnerHolder;
    std::unique_ptr<RunnerHolder> runner_;
};
} // namespace captureipc

#endif // _WIN32
