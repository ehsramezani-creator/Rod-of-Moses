#include "WebcamCapture.h"
#include "Diagnostics.h"
#include "WindowsCameraDeviceProvider.h"
#include "detail/AsyncFrameState.h"
#include "detail/AsyncSourceReaderCallback.h"
#include "detail/AsyncSourceReaderSession.h"

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio/registry.hpp>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <utility>

#ifdef _WIN32
#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#endif

#ifdef _WIN32
namespace webcam_detail
{
namespace
{
    HRESULT copySampleToBgr(
        IMFSample* sample,
        int width,
        int height,
        cv::Mat& frame) noexcept
    {
        frame.release();
        if (!sample || width <= 0 || height <= 0)
            return E_INVALIDARG;

        IMFMediaBuffer* buffer = nullptr;
        HRESULT hr = sample->ConvertToContiguousBuffer(&buffer);
        if (FAILED(hr) || !buffer)
            return FAILED(hr) ? hr : E_POINTER;

        BYTE* bytes = nullptr;
        DWORD maxLength = 0;
        DWORD currentLength = 0;
        hr = buffer->Lock(&bytes, &maxLength, &currentLength);

        if (SUCCEEDED(hr))
        {
            static_cast<void>(maxLength);
            try
            {
                const auto widthValue = static_cast<std::size_t>(width);
                const auto heightValue = static_cast<std::size_t>(height);
                if (widthValue > std::numeric_limits<std::size_t>::max() / 4U)
                    hr = E_INVALIDARG;
                else
                {
                    const std::size_t rowBytes = widthValue * 4U;
                    if (heightValue >
                        std::numeric_limits<std::size_t>::max() / rowBytes)
                    {
                        hr = E_INVALIDARG;
                    }
                    else
                    {
                        const std::size_t required = rowBytes * heightValue;
                        if (!bytes)
                            hr = E_POINTER;
                        else if (static_cast<std::size_t>(currentLength) < required)
                            hr = E_FAIL;
                        else
                        {
                            cv::Mat bgra(height, width, CV_8UC4);
                            for (int row = 0; row < height; ++row)
                            {
                                std::memcpy(
                                    bgra.ptr(row),
                                    bytes + static_cast<std::size_t>(row) * rowBytes,
                                    rowBytes);
                            }
                            cv::cvtColor(bgra, frame, cv::COLOR_BGRA2BGR);
                        }
                    }
                }
            }
            catch (...)
            {
                hr = E_OUTOFMEMORY;
                frame.release();
            }

            // Always unlock after a successful Lock, including conversion errors.
            const HRESULT unlockResult = buffer->Unlock();
            if (SUCCEEDED(hr) && FAILED(unlockResult))
                hr = unlockResult;
        }

        buffer->Release();
        if (FAILED(hr))
            frame.release();
        return hr;
    }

    class MediaFoundationSourceReaderOperations final
        : public webcam_detail::IAsyncSourceReaderOperations
    {
    public:
        explicit MediaFoundationSourceReaderOperations(
            IMFSourceReader* reader) noexcept
            : reader_(reader)
        {
        }

        // Non-owning adapter: WindowsCapture retains the COM reader and
        // releases it only after this session has drained its callbacks.

        std::int32_t readSample() noexcept override
        {
            if (!reader_)
                return static_cast<std::int32_t>(E_POINTER);

            return static_cast<std::int32_t>(reader_->ReadSample(
                MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                0, nullptr, nullptr, nullptr, nullptr));
        }

        std::int32_t flush() noexcept override
        {
            if (!reader_)
                return static_cast<std::int32_t>(E_POINTER);

            return static_cast<std::int32_t>(
                reader_->Flush(MF_SOURCE_READER_ALL_STREAMS));
        }

    private:
        IMFSourceReader* reader_ = nullptr;
    };

    class AsyncSourceReaderCallback final : public IMFSourceReaderCallback
    {
    public:
        explicit AsyncSourceReaderCallback(
            std::shared_ptr<webcam_detail::AsyncFrameState> state)
            : state_(std::move(state))
        {
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(
            REFIID interfaceId,
            void** object) override
        {
            if (!object)
                return E_POINTER;

            *object = nullptr;
            if (interfaceId == IID_IUnknown ||
                interfaceId == __uuidof(IMFSourceReaderCallback))
            {
                *object = static_cast<IMFSourceReaderCallback*>(this);
                AddRef();
                return S_OK;
            }

            return E_NOINTERFACE;
        }

        ULONG STDMETHODCALLTYPE AddRef() override
        {
            return referenceCount_.fetch_add(1, std::memory_order_relaxed) + 1;
        }

        ULONG STDMETHODCALLTYPE Release() override
        {
            const ULONG remaining =
                referenceCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
            if (remaining == 0)
                delete this;
            return remaining;
        }

        HRESULT STDMETHODCALLTYPE OnReadSample(
            HRESULT status,
            DWORD,
            DWORD streamFlags,
            LONGLONG,
            IMFSample* sample) override
        {
            state_->beginCallback();
            const auto pendingRequestId = state_->pendingDiagnosticsRequest();
            const auto pendingTicks = state_->pendingReadTicks();
            const auto pendingFrequency = state_->pendingReadFrequency();
            const auto pendingDomain = state_->pendingReadDomain();
            const auto callbackEntry = framecore::diagnostics::sampleClock();
            if (pendingDomain != 0 && pendingDomain == callbackEntry.domain && pendingFrequency == callbackEntry.frequency && callbackEntry.ticks >= pendingTicks)
            {
                framecore::diagnostics::LifecycleRecord delay;
                delay.backend = framecore::diagnostics::Backend::MediaFoundationSourceReader;
                delay.operation = framecore::diagnostics::Operation::Read;
                delay.stage = framecore::diagnostics::Stage::ReadSampleCallbackDelay;
                delay.requestId = pendingRequestId;
                delay.sourceGeneration = state_->diagnosticsGeneration();
                delay.startTicks = pendingTicks; delay.endTicks = callbackEntry.ticks;
                delay.qpcFrequency = pendingFrequency; delay.clockDomain = pendingDomain;
                delay.outcome = framecore::diagnostics::Outcome::Completed;
                if (auto* collector = state_->diagnosticsCollector()) collector->record(delay);
            }
            framecore::diagnostics::ScopedStageTimer callbackTimer(state_->diagnosticsCollector(), framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::ReadSampleCallback, framecore::diagnostics::Stage::OnReadSampleEnter, pendingRequestId, state_->diagnosticsGeneration());
            const auto capturedAt = webcam_detail::AsyncFrameState::Clock::now();
            HRESULT sampleStatus = status;
            cv::Mat frame;
            const bool endOfStream =
                (streamFlags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;

            try
            {
                if (SUCCEEDED(sampleStatus) &&
                    (streamFlags & MF_SOURCE_READERF_ERROR) != 0)
                {
                    sampleStatus = E_FAIL;
                }

                if (SUCCEEDED(sampleStatus) && sample && !endOfStream)
                {
                    const auto [width, height] = state_->frameSize();
                    sampleStatus = copySampleToBgr(
                        sample, width, height, frame);
                }
            }
            catch (...)
            {
                sampleStatus = E_OUTOFMEMORY;
                frame.release();
            }

            framecore::diagnostics::ScopedStageTimer completionTimer(state_->diagnosticsCollector(), framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Read, framecore::diagnostics::Stage::PendingReadComplete, pendingRequestId, state_->diagnosticsGeneration());
            state_->completeRead(
                std::move(frame),
                static_cast<std::int32_t>(sampleStatus),
                endOfStream,
                capturedAt);
            completionTimer.setOutcome(sampleStatus < 0 ? framecore::diagnostics::Outcome::BackendError : framecore::diagnostics::Outcome::Completed, sampleStatus);
            callbackTimer.setOutcome(sampleStatus < 0 ? framecore::diagnostics::Outcome::BackendError : framecore::diagnostics::Outcome::Completed, sampleStatus);
            framecore::diagnostics::recordInstant(state_->diagnosticsCollector(), framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::ReadSampleCallback, framecore::diagnostics::Stage::OnReadSampleExit, pendingRequestId, state_->diagnosticsGeneration(), sampleStatus < 0 ? framecore::diagnostics::Outcome::BackendError : framecore::diagnostics::Outcome::Completed, sampleStatus);
            state_->endCallback();
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE OnFlush(DWORD) override
        {
            state_->beginCallback();
            const auto flushTicks = state_->flushTicks();
            const auto flushFrequency = state_->flushFrequency();
            const auto flushDomain = state_->flushDomain();
            const auto flushCallbackEntry = framecore::diagnostics::sampleClock();
            if (flushDomain != 0 && flushDomain == flushCallbackEntry.domain && flushFrequency == flushCallbackEntry.frequency && flushCallbackEntry.ticks >= flushTicks)
            {
                framecore::diagnostics::LifecycleRecord delay;
                delay.backend = framecore::diagnostics::Backend::MediaFoundationSourceReader;
                delay.operation = framecore::diagnostics::Operation::ReadSampleCallback;
                delay.stage = framecore::diagnostics::Stage::OnFlushDelay;
                delay.requestId = state_->diagnosticsRequestId();
                delay.sourceGeneration = state_->diagnosticsGeneration();
                delay.startTicks = flushTicks; delay.endTicks = flushCallbackEntry.ticks;
                delay.qpcFrequency = flushFrequency; delay.clockDomain = flushDomain;
                delay.outcome = framecore::diagnostics::Outcome::Completed;
                if (auto* collector = state_->diagnosticsCollector()) collector->record(delay);
            }
            framecore::diagnostics::ScopedStageTimer flushCallbackTimer(state_->diagnosticsCollector(), framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::ReadSampleCallback, framecore::diagnostics::Stage::OnFlush, state_->diagnosticsRequestId(), state_->diagnosticsGeneration());
            state_->completeFlush();
            flushCallbackTimer.setOutcome(framecore::diagnostics::Outcome::Completed);
            state_->endCallback();
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE OnEvent(DWORD, IMFMediaEvent* event) override
        {
            state_->beginCallback();
            HRESULT eventStatus = S_OK;
            MediaEventType eventType = MEUnknown;
            if (!event)
            {
                eventStatus = E_POINTER;
            }
            else
            {
                HRESULT queryResult = event->GetType(&eventType);
                if (FAILED(queryResult))
                {
                    eventStatus = queryResult;
                }
                else if (eventType == MEError ||
                         eventType == MEVideoCaptureDeviceRemoved ||
                         eventType == MEVideoCaptureDevicePreempted)
                {
                    queryResult = event->GetStatus(&eventStatus);
                    if (FAILED(queryResult))
                        eventStatus = queryResult;
                    else if (SUCCEEDED(eventStatus))
                        eventStatus = E_FAIL;
                }
                // MENonFatalError is intentionally not promoted to a terminal
                // source failure; Media Foundation distinguishes it from MEError.
            }
            if (eventType == MEError || eventType == MEVideoCaptureDeviceRemoved ||
                eventType == MEVideoCaptureDevicePreempted)
            {
                const auto outcome = (eventType == MEVideoCaptureDeviceRemoved ||
                                      eventType == MEVideoCaptureDevicePreempted)
                    ? framecore::diagnostics::Outcome::SourceLost
                    : framecore::diagnostics::Outcome::BackendError;
                framecore::diagnostics::recordInstant(state_->diagnosticsCollector(),
                    framecore::diagnostics::Backend::MediaFoundationSourceReader,
                    framecore::diagnostics::Operation::ReadSampleCallback,
                    framecore::diagnostics::Stage::DeviceEvent,
                    state_->diagnosticsRequestId(), state_->diagnosticsGeneration(),
                    outcome, static_cast<std::int64_t>(eventType));
            }
            state_->completeEventStatus(static_cast<std::int32_t>(eventStatus));
            state_->endCallback();
            return S_OK;
        }

    private:
        ~AsyncSourceReaderCallback() = default;

        std::atomic<ULONG> referenceCount_{1};
        std::shared_ptr<webcam_detail::AsyncFrameState> state_;
    };
}

IMFSourceReaderCallback* createAsyncSourceReaderCallback(
    std::shared_ptr<AsyncFrameState> state) noexcept
{
    if (!state)
        return nullptr;
    return new (std::nothrow) AsyncSourceReaderCallback(std::move(state));
}
}

struct WebcamCapture::WindowsCapture
{
    IMFMediaSource* mediaSource = nullptr;
    IMFSourceReader* reader = nullptr; // Owned here; released after session close.
    std::shared_ptr<webcam_detail::AsyncFrameState> state;
    std::unique_ptr<webcam_detail::AsyncSourceReaderSession> session;
    mutable std::mutex sessionMutex;
    bool ownsCom = false;
    bool mediaFoundationStarted = false;
    int width = 0;
    int height = 0;
    framecore::diagnostics::Collector* diagnosticsCollector = nullptr;
    std::uint64_t diagnosticsRequestId = 0;
    std::uint64_t diagnosticsSourceGeneration = 0;

    void setDiagnosticsContext(framecore::diagnostics::Collector* collector, std::uint64_t requestId, std::uint64_t generation) noexcept
    {
        diagnosticsCollector = collector; diagnosticsRequestId = requestId; diagnosticsSourceGeneration = generation;
    }

    ~WindowsCapture()
    {
        close();
    }

    void close()
    {
        std::lock_guard sessionLock(sessionMutex);
        if (session)
        {
            // The session keeps the Source Reader adapter and callback state
            // alive until Flush/read completion and callback quiescence.
            session->close();
            session.reset();
        }
        else if (reader && state)
        {
            // Open can fail before the injectable session is constructed.
            // Preserve the same conservative callback-lifetime fallback.
            state->beginFlush();
            const auto flushStarted = framecore::diagnostics::sampleClock();
            state->setFlushClock(flushStarted.ticks, flushStarted.frequency, flushStarted.domain);
            framecore::diagnostics::ScopedStageTimer flushTimer(diagnosticsCollector, framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::FlushCall, diagnosticsRequestId, diagnosticsSourceGeneration);
            const HRESULT flushResult = reader->Flush(MF_SOURCE_READER_ALL_STREAMS);
            flushTimer.setOutcome(FAILED(flushResult) ? framecore::diagnostics::Outcome::BackendError : framecore::diagnostics::Outcome::Completed, flushResult);
            framecore::diagnostics::ScopedStageTimer quiescenceTimer(diagnosticsCollector, framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::CallbackQuiescence, diagnosticsRequestId, diagnosticsSourceGeneration);
            if (SUCCEEDED(flushResult))
                state->waitForFlush();
            else
                state->waitForReadAndCallbacks();
            quiescenceTimer.setOutcome(framecore::diagnostics::Outcome::Completed, flushResult);
            state->clearFlushClock();
        }
        else if (state)
        {
            state->stopWithoutFlush();
            state->waitForReadAndCallbacks();
        }

        if (reader)
        {
            framecore::diagnostics::ScopedStageTimer releaseTimer(diagnosticsCollector, framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::ComRelease, diagnosticsRequestId, diagnosticsSourceGeneration);
            reader->Release();
            releaseTimer.setOutcome(framecore::diagnostics::Outcome::Completed);
            reader = nullptr;
        }
        state.reset();

        if (mediaSource)
        {
            framecore::diagnostics::ScopedStageTimer releaseTimer(diagnosticsCollector, framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::ComRelease, diagnosticsRequestId, diagnosticsSourceGeneration);
            mediaSource->Shutdown();
            mediaSource->Release();
            releaseTimer.setOutcome(framecore::diagnostics::Outcome::Completed);
            mediaSource = nullptr;
        }
        if (mediaFoundationStarted)
        {
            MFShutdown();
            mediaFoundationStarted = false;
        }
        if (ownsCom)
        {
            CoUninitialize();
            ownsCom = false;
        }

        width = 0;
        height = 0;
    }

    bool open(const std::string& symbolicLink)
    {
        close();

        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ownsCom = (comResult == S_OK || comResult == S_FALSE);
        if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE)
            return false;

        HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
        if (FAILED(hr))
        {
            close();
            return false;
        }
        mediaFoundationStarted = true;

        IMFAttributes* attributes = nullptr;
        hr = MFCreateAttributes(&attributes, 2);
        if (SUCCEEDED(hr))
        {
            hr = attributes->SetGUID(
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
        }

        if (SUCCEEDED(hr))
        {
            const int wideLength = MultiByteToWideChar(
                CP_UTF8, 0, symbolicLink.c_str(), -1, nullptr, 0);
            if (wideLength <= 0)
                hr = E_INVALIDARG;
            else
            {
                std::wstring wideLink(
                    static_cast<std::size_t>(wideLength), L'\0');
                MultiByteToWideChar(
                    CP_UTF8, 0, symbolicLink.c_str(), -1,
                    wideLink.data(), wideLength);
                hr = attributes->SetString(
                    MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
                    wideLink.c_str());
            }
        }

        if (SUCCEEDED(hr))
            hr = MFCreateDeviceSource(attributes, &mediaSource);
        if (attributes)
            attributes->Release();

        state = std::make_shared<webcam_detail::AsyncFrameState>();
        state->setDiagnosticsContext(diagnosticsCollector, diagnosticsRequestId, diagnosticsSourceGeneration);
        auto* callback = webcam_detail::createAsyncSourceReaderCallback(state);
        if (!callback)
            hr = E_OUTOFMEMORY;

        IMFAttributes* readerAttributes = nullptr;
        if (SUCCEEDED(hr))
            hr = MFCreateAttributes(&readerAttributes, 2);
        if (SUCCEEDED(hr))
        {
            hr = readerAttributes->SetUINT32(
                MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        }
        if (SUCCEEDED(hr))
        {
            hr = readerAttributes->SetUnknown(
                MF_SOURCE_READER_ASYNC_CALLBACK, callback);
        }
        if (SUCCEEDED(hr))
        {
            framecore::diagnostics::ScopedStageTimer readerTimer(diagnosticsCollector, framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Open, framecore::diagnostics::Stage::SourceReaderCreate, diagnosticsRequestId, diagnosticsSourceGeneration);
            hr = MFCreateSourceReaderFromMediaSource(mediaSource, readerAttributes, &reader);
            readerTimer.setOutcome(FAILED(hr) ? framecore::diagnostics::Outcome::BackendError : framecore::diagnostics::Outcome::Completed, hr);
        }
        if (readerAttributes)
            readerAttributes->Release();
        if (callback)
            callback->Release();

        if (SUCCEEDED(hr) && reader && state)
        {
            auto operations =
                std::make_unique<webcam_detail::MediaFoundationSourceReaderOperations>(reader);
            auto newSession =
                std::make_unique<webcam_detail::AsyncSourceReaderSession>(
                    state, std::move(operations));
            std::lock_guard sessionLock(sessionMutex);
            session = std::move(newSession);
        }

        framecore::diagnostics::ScopedStageTimer negotiationTimer(diagnosticsCollector, framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Open, framecore::diagnostics::Stage::MediaTypeNegotiation, diagnosticsRequestId, diagnosticsSourceGeneration);
        IMFMediaType* mediaType = nullptr;
        if (SUCCEEDED(hr))
            hr = MFCreateMediaType(&mediaType);
        if (SUCCEEDED(hr))
            hr = mediaType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(hr))
            hr = mediaType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        if (SUCCEEDED(hr))
        {
            hr = reader->SetCurrentMediaType(
                MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, mediaType);
        }
        if (mediaType)
            mediaType->Release();

        IMFMediaType* currentType = nullptr;
        if (SUCCEEDED(hr))
        {
            hr = reader->GetCurrentMediaType(
                MF_SOURCE_READER_FIRST_VIDEO_STREAM, &currentType);
        }
        UINT32 frameWidth = 0;
        UINT32 frameHeight = 0;
        if (SUCCEEDED(hr))
        {
            hr = MFGetAttributeSize(
                currentType, MF_MT_FRAME_SIZE, &frameWidth, &frameHeight);
        }
        if (currentType)
            currentType->Release();
        negotiationTimer.setOutcome(FAILED(hr) ? framecore::diagnostics::Outcome::BackendError : framecore::diagnostics::Outcome::Completed, hr);

        if (FAILED(hr) || frameWidth == 0 || frameHeight == 0)
        {
            close();
            return false;
        }

        width = static_cast<int>(frameWidth);
        height = static_cast<int>(frameHeight);
        state->setFrameSize(width, height);

        // The injectable session owns read scheduling and preserves the
        // Source Reader adapter until callback quiescence during close.
        bool started = false;
        if (SUCCEEDED(hr))
        {
            std::lock_guard sessionLock(sessionMutex);
            started = session && session->start();
        }
        if (SUCCEEDED(hr) && !started)
            hr = E_FAIL;

        if (FAILED(hr))
        {
            close();
            return false;
        }

        return true;
    }

    bool read(
        cv::Mat& frame,
        std::chrono::steady_clock::time_point& capturedAt)
    {
        frame.release();
        capturedAt = {};

        std::lock_guard sessionLock(sessionMutex);
        return session && session->read(frame, capturedAt);
    }

    bool isOpened() const
    {
        std::lock_guard sessionLock(sessionMutex);
        return session && session->isOpened();
    }
};
#else
struct WebcamCapture::WindowsCapture {};
#endif

WebcamCapture::WebcamCapture() = default;

void WebcamCapture::setDiagnosticsContext(
    framecore::diagnostics::Collector* collector, std::uint64_t requestId,
    std::uint64_t sourceGeneration) noexcept
{
    diagnosticsCollector_ = collector;
    diagnosticsRequestId_ = requestId;
    diagnosticsSourceGeneration_ = sourceGeneration;
    if (windowsCapture_)
        windowsCapture_->setDiagnosticsContext(collector, requestId, sourceGeneration);
}

WebcamCapture::~WebcamCapture()
{
    release();
}

std::vector<WebcamCapture::CameraInfo>
WebcamCapture::discover(int maxIndex)
{
    std::vector<CameraInfo> cameras;
    if (maxIndex <= 0)
        return cameras;

#ifdef _WIN32
    const auto devices = WindowsCameraDeviceProvider::enumerate();
    const int count = std::min(
        maxIndex, static_cast<int>(devices.size()));

    cameras.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
    {
        CameraInfo info;
        info.index = i; // UI row/ordinal only; never used as device identity.
        info.backend = cv::CAP_MSMF;
        info.backendName = "Media Foundation";
        info.displayName = devices[static_cast<std::size_t>(i)].displayName;
        info.symbolicLink = devices[static_cast<std::size_t>(i)].symbolicLink;
        cameras.push_back(std::move(info));
    }
#else
    const auto backends = cv::videoio_registry::getCameraBackends();

    for (const auto backend : backends)
    {
        const int backendId = static_cast<int>(backend);

        for (int index = 0; index < maxIndex; ++index)
        {
            const auto existingIndex = std::find_if(
                cameras.begin(), cameras.end(),
                [index](const CameraInfo& existing)
                {
                    return existing.index == index;
                });
            if (existingIndex != cameras.end())
                continue;

            cv::VideoCapture probe;
            if (!probe.open(index, backendId))
                continue;

            cv::Mat frame;
            if (probe.read(frame) && !frame.empty())
            {
                CameraInfo info;
                info.index = index;
                info.backend = backendId;
                info.backendName = probe.getBackendName();
                info.width = frame.cols;
                info.height = frame.rows;
                info.displayName = "Camera " + std::to_string(index);
                cameras.push_back(std::move(info));
            }
            probe.release();
        }
    }
#endif

    return cameras;
}

bool WebcamCapture::open(const CameraInfo& camera)
{
#ifdef _WIN32
    if (!camera.symbolicLink.empty())
    {
        release();
        auto capture = std::make_unique<WindowsCapture>();
        capture->setDiagnosticsContext(diagnosticsCollector_, diagnosticsRequestId_, diagnosticsSourceGeneration_);
        if (!capture->open(camera.symbolicLink))
            return false;

        width_ = capture->width;
        height_ = capture->height;
        cameraIndex_ = camera.index;
        backend_ = cv::CAP_MSMF;
        windowsCapture_ = std::move(capture);
        return true;
    }
#endif
    return open(camera.index, camera.backend);
}

bool WebcamCapture::open(int index, int backend)
{
    framecore::diagnostics::ScopedStageTimer openTimer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Open, framecore::diagnostics::Stage::OpenCvOpen, diagnosticsRequestId_, diagnosticsSourceGeneration_);
    openTimer.setOutcome(framecore::diagnostics::Outcome::BackendError);
    release();
    if (index < 0 || !capture_.open(index, backend))
    {
        release();
        return false;
    }

    cameraIndex_ = index;
    backend_ = backend;
    width_ = static_cast<int>(capture_.get(cv::CAP_PROP_FRAME_WIDTH));
    height_ = static_cast<int>(capture_.get(cv::CAP_PROP_FRAME_HEIGHT));
    openTimer.setOutcome(framecore::diagnostics::Outcome::Completed, capture_.getBackend());
    return true;
}

bool WebcamCapture::isOpened() const
{
#ifdef _WIN32
    if (windowsCapture_)
        return windowsCapture_->isOpened();
#endif
    return capture_.isOpened();
}

bool WebcamCapture::read(cv::Mat& frame)
{
#ifdef _WIN32
    if (windowsCapture_)
    {
        if (!windowsCapture_->read(frame, lastFrameCapturedAt_))
        {
            frame.release();
            lastFrameCapturedAt_ = {};
            return false;
        }
        return !frame.empty();
    }
#endif

    framecore::diagnostics::ScopedStageTimer readTimer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Read, framecore::diagnostics::Stage::OpenCvRead, diagnosticsRequestId_, diagnosticsSourceGeneration_);
    readTimer.setOutcome(framecore::diagnostics::Outcome::NoFrameYet, capture_.getBackend());
    if (!capture_.isOpened() || !capture_.read(frame) || frame.empty())
    {
        frame.release();
        lastFrameCapturedAt_ = {};
        return false;
    }

    lastFrameCapturedAt_ = std::chrono::steady_clock::now();
    readTimer.setOutcome(framecore::diagnostics::Outcome::Completed, capture_.getBackend());
    return true;
}

int WebcamCapture::getWidth() const
{
#ifdef _WIN32
    if (windowsCapture_)
        return windowsCapture_->width;
#endif
    return capture_.isOpened() ? width_ : 0;
}

int WebcamCapture::getHeight() const
{
#ifdef _WIN32
    if (windowsCapture_)
        return windowsCapture_->height;
#endif
    return capture_.isOpened() ? height_ : 0;
}

int WebcamCapture::getBackend() const
{
    return backend_;
}

int WebcamCapture::getCameraIndex() const
{
    return cameraIndex_;
}

std::chrono::steady_clock::time_point WebcamCapture::getLastFrameCapturedAt() const
{
    return lastFrameCapturedAt_;
}

void WebcamCapture::release()
{
    if (capture_.isOpened())
    {
        const int backendId = capture_.getBackend();
        framecore::diagnostics::ScopedStageTimer releaseTimer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::OpenCvRelease, diagnosticsRequestId_, diagnosticsSourceGeneration_);
        capture_.release();
        releaseTimer.setOutcome(framecore::diagnostics::Outcome::Completed, backendId);
    }
    windowsCapture_.reset();
    cameraIndex_ = -1;
    backend_ = cv::CAP_ANY;
    width_ = 0;
    height_ = 0;
    lastFrameCapturedAt_ = {};
}
