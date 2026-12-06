#include "WebcamCapture.h"
#include "WindowsCameraDeviceProvider.h"
#include "detail/AsyncFrameState.h"
#include "detail/AsyncSourceReaderCallback.h"
#include "detail/AsyncSourceReaderSession.h"

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio/registry.hpp>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <exception>
#include <limits>
#include <mutex>
#include <new>
#include <thread>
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
    class CallbackActivityGuard final
    {
    public:
        explicit CallbackActivityGuard(
            webcam_detail::AsyncFrameState& state) noexcept
            : state_(state)
        {
            state_.beginCallback();
        }

        ~CallbackActivityGuard()
        {
            state_.endCallback();
        }

        CallbackActivityGuard(const CallbackActivityGuard&) = delete;
        CallbackActivityGuard& operator=(const CallbackActivityGuard&) = delete;

    private:
        webcam_detail::AsyncFrameState& state_;
    };

    HRESULT copyLockedBufferToBgr(
        BYTE* bytes,
        DWORD maxLength,
        DWORD currentLength,
        int width,
        int height,
        LONG stride,
        cv::Mat& bgraScratch,
        cv::Mat& frame) noexcept
    {
        if (!bytes)
            return E_POINTER;
        if (width <= 0 || height <= 0 || stride <= 0)
            return E_INVALIDARG;

        const auto widthValue = static_cast<std::size_t>(width);
        const auto heightValue = static_cast<std::size_t>(height);
        const auto strideValue = static_cast<std::size_t>(stride);
        if (widthValue > std::numeric_limits<std::size_t>::max() / 4U)
            return E_INVALIDARG;

        const std::size_t rowBytes = widthValue * 4U;
        if (strideValue < rowBytes ||
            heightValue > std::numeric_limits<std::size_t>::max() / strideValue)
            return E_INVALIDARG;

        const std::size_t requiredBytes = strideValue * heightValue;
        if (requiredBytes > maxLength || requiredBytes > currentLength)
            return E_FAIL;

        try
        {
            bgraScratch.create(height, width, CV_8UC4);
            for (int row = 0; row < height; ++row)
            {
                const std::size_t sourceOffset =
                    static_cast<std::size_t>(row) * strideValue;
                std::memcpy(
                    bgraScratch.ptr(row), bytes + sourceOffset, rowBytes);
            }
            cv::cvtColor(bgraScratch, frame, cv::COLOR_BGRA2BGR);
        }
        catch (...)
        {
            frame.release();
            return E_OUTOFMEMORY;
        }

        return S_OK;
    }

    HRESULT copySampleToBgr(
        IMFSample* sample,
        int width,
        int height,
        LONG stride,
        cv::Mat& bgraScratch,
        cv::Mat& frame) noexcept
    {
        frame.release();
        if (!sample || width <= 0 || height <= 0 || stride <= 0)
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
            hr = copyLockedBufferToBgr(
                bytes, maxLength, currentLength, width, height,
                stride, bgraScratch, frame);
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
            CallbackActivityGuard callbackGuard(*state_);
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
                    const auto [width, height, stride] = state_->frameSize();
                    sampleStatus = copySampleToBgr(
                        sample, width, height, stride, bgraScratch_, frame);
                }
            }
            catch (...)
            {
                sampleStatus = E_OUTOFMEMORY;
                frame.release();
            }

            state_->completeRead(
                std::move(frame),
                static_cast<std::int32_t>(sampleStatus),
                endOfStream,
                capturedAt);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE OnFlush(DWORD) override
        {
            CallbackActivityGuard callbackGuard(*state_);
            state_->completeFlush();
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE OnEvent(DWORD, IMFMediaEvent* event) override
        {
            CallbackActivityGuard callbackGuard(*state_);
            HRESULT eventStatus = S_OK;
            if (!event)
            {
                eventStatus = E_POINTER;
            }
            else
            {
                MediaEventType eventType = MEUnknown;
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
            state_->completeEventStatus(static_cast<std::int32_t>(eventStatus));
            return S_OK;
        }

    private:
        ~AsyncSourceReaderCallback() = default;

        std::atomic<ULONG> referenceCount_{1};
        std::shared_ptr<webcam_detail::AsyncFrameState> state_;
        cv::Mat bgraScratch_;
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
    LONG frameStride_ = 0;
    std::thread::id ownerThread{};

    ~WindowsCapture()
    {
        close();
    }

    void drainCallbacks()
    {
        if (session)
        {
            session->close();
            session.reset();
            return;
        }
        if (!state)
            return;

        if (reader)
        {
            state->beginFlush();
            const HRESULT flushResult =
                reader->Flush(MF_SOURCE_READER_ALL_STREAMS);
            if (SUCCEEDED(flushResult))
                state->waitForFlush();
            else
                state->waitForReadAndCallbacks();
            return;
        }

        state->stopWithoutFlush();
        state->waitForReadAndCallbacks();
    }

    void releaseMediaFoundationResources()
    {
        if (reader)
        {
            reader->Release();
            reader = nullptr;
        }
        state.reset();

        if (mediaSource)
        {
            const HRESULT shutdownStatus = mediaSource->Shutdown();
            if (FAILED(shutdownStatus))
                OutputDebugStringA("A-Webcam: IMFMediaSource::Shutdown failed.\\n");
            mediaSource->Release();
            mediaSource = nullptr;
        }
        if (mediaFoundationStarted)
        {
            const HRESULT shutdownStatus = MFShutdown();
            if (FAILED(shutdownStatus))
                OutputDebugStringA("A-Webcam: MFShutdown failed.\\n");
            mediaFoundationStarted = false;
        }
        if (ownsCom)
        {
            CoUninitialize();
            ownsCom = false;
        }
    }

    void close()
    {
        if (ownerThread != std::thread::id{} &&
            ownerThread != std::this_thread::get_id())
        {
            std::terminate();
        }

        std::lock_guard sessionLock(sessionMutex);
        drainCallbacks();
        releaseMediaFoundationResources();
        width = 0;
        height = 0;
        frameStride_ = 0;
        ownerThread = {};
    }

    HRESULT initializeMediaFoundation()
    {
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ownsCom = (comResult == S_OK || comResult == S_FALSE);
        if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE)
            return comResult;

        const HRESULT startupResult = MFStartup(MF_VERSION, MFSTARTUP_FULL);
        mediaFoundationStarted = SUCCEEDED(startupResult);
        return startupResult;
    }

    HRESULT createMediaSource(const std::string& symbolicLink)
    {
        IMFAttributes* attributes = nullptr;
        HRESULT hr = MFCreateAttributes(&attributes, 2);
        if (SUCCEEDED(hr) && !attributes)
            hr = E_POINTER;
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
                const int convertedLength = MultiByteToWideChar(
                    CP_UTF8, 0, symbolicLink.c_str(), -1,
                    wideLink.data(), wideLength);
                if (convertedLength != wideLength)
                    hr = E_INVALIDARG;
                else
                    hr = attributes->SetString(
                        MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
                        wideLink.c_str());
            }
        }

        if (SUCCEEDED(hr))
            hr = MFCreateDeviceSource(attributes, &mediaSource);
        if (attributes)
            attributes->Release();
        return hr;
    }

    HRESULT createReader()
    {
        state = std::make_shared<webcam_detail::AsyncFrameState>();
        auto* callback = webcam_detail::createAsyncSourceReaderCallback(state);
        if (!callback)
            return E_OUTOFMEMORY;

        IMFAttributes* readerAttributes = nullptr;
        HRESULT hr = MFCreateAttributes(&readerAttributes, 2);
        if (SUCCEEDED(hr) && !readerAttributes)
            hr = E_POINTER;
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
            hr = MFCreateSourceReaderFromMediaSource(
                mediaSource, readerAttributes, &reader);
        }

        if (readerAttributes)
            readerAttributes->Release();
        callback->Release();

        if (SUCCEEDED(hr) && reader)
        {
            auto operations =
                std::make_unique<webcam_detail::MediaFoundationSourceReaderOperations>(reader);
            auto newSession =
                std::make_unique<webcam_detail::AsyncSourceReaderSession>(
                    state, std::move(operations));
            std::lock_guard sessionLock(sessionMutex);
            session = std::move(newSession);
        }
        return hr;
    }

    HRESULT setRequestedMediaType()
    {
        if (!reader)
            return E_POINTER;

        IMFMediaType* mediaType = nullptr;
        HRESULT hr = MFCreateMediaType(&mediaType);
        if (SUCCEEDED(hr) && !mediaType)
            hr = E_POINTER;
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
        return hr;
    }

    HRESULT readFrameLayout()
    {
        IMFMediaType* currentType = nullptr;
        HRESULT hr = reader->GetCurrentMediaType(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM, &currentType);
        if (FAILED(hr) || !currentType)
        {
            if (currentType)
                currentType->Release();
            return FAILED(hr) ? hr : E_POINTER;
        }

        UINT32 frameWidth = 0;
        UINT32 frameHeight = 0;
        hr = MFGetAttributeSize(
            currentType, MF_MT_FRAME_SIZE, &frameWidth, &frameHeight);

        constexpr UINT32 MaxFrameDimension = 16384U;
        constexpr std::size_t MaxFrameBufferBytes = 256U * 1024U * 1024U;
        UINT32 strideAttribute = 0;
        if (SUCCEEDED(hr))
        {
            const HRESULT strideResult =
                currentType->GetUINT32(MF_MT_DEFAULT_STRIDE, &strideAttribute);
            if (SUCCEEDED(strideResult))
            {
                if (strideAttribute >
                    static_cast<UINT32>(std::numeric_limits<LONG>::max()))
                    hr = E_INVALIDARG;
                else
                    frameStride_ = static_cast<LONG>(strideAttribute);
            }
            else if (frameWidth <=
                static_cast<UINT32>(std::numeric_limits<LONG>::max() / 4))
            {
                frameStride_ = static_cast<LONG>(frameWidth * 4U);
            }
            else
            {
                hr = E_INVALIDARG;
            }
        }
        currentType->Release();

        if (FAILED(hr) || frameWidth == 0 || frameHeight == 0 ||
            frameWidth > MaxFrameDimension || frameHeight > MaxFrameDimension ||
            frameWidth > static_cast<UINT32>(std::numeric_limits<int>::max()) ||
            frameHeight > static_cast<UINT32>(std::numeric_limits<int>::max()) ||
            frameStride_ < static_cast<LONG>(frameWidth * 4U) ||
            frameStride_ > std::numeric_limits<int>::max() ||
            static_cast<std::size_t>(frameStride_) >
                MaxFrameBufferBytes / static_cast<std::size_t>(frameHeight))
        {
            return FAILED(hr) ? hr : E_INVALIDARG;
        }

        width = static_cast<int>(frameWidth);
        height = static_cast<int>(frameHeight);
        state->setFrameSize(width, height, static_cast<int>(frameStride_));
        return S_OK;
    }

    HRESULT configureReader()
    {
        const HRESULT typeStatus = setRequestedMediaType();
        if (FAILED(typeStatus))
            return typeStatus;
        return readFrameLayout();
    }

    bool startReader()
    {
        std::lock_guard sessionLock(sessionMutex);
        return session && session->start();
    }

    bool open(const std::string& symbolicLink)
    {
        close();

        try
        {
            HRESULT hr = initializeMediaFoundation();
            if (SUCCEEDED(hr))
                ownerThread = std::this_thread::get_id();
            if (SUCCEEDED(hr))
                hr = createMediaSource(symbolicLink);
            if (SUCCEEDED(hr))
                hr = createReader();
            if (SUCCEEDED(hr))
                hr = configureReader();
            if (FAILED(hr) || !startReader())
            {
                close();
                return false;
            }
        }
        catch (...)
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
        if (ownerThread != std::this_thread::get_id())
            return false;
        capturedAt = {};

        std::lock_guard sessionLock(sessionMutex);
        return session && session->read(frame, capturedAt);
    }

    bool isOpened() const
    {
        if (ownerThread != std::this_thread::get_id())
            return false;
        std::lock_guard sessionLock(sessionMutex);
        return session && session->isOpened();
    }
};
#else
struct WebcamCapture::WindowsCapture {};
#endif

#ifndef _WIN32
namespace
{
    void discoverOpenCvBackend(
        int backendId,
        int maxIndex,
        std::vector<WebcamCapture::CameraInfo>& cameras)
    {
        for (int index = 0; index < maxIndex; ++index)
        {
            const auto existingIndex = std::find_if(
                cameras.begin(), cameras.end(),
                [index](const WebcamCapture::CameraInfo& existing)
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
                WebcamCapture::CameraInfo info;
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
}
#endif

WebcamCapture::WebcamCapture() = default;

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

    constexpr int MaxCameraProbeCount = 64;
    const int boundedMaxIndex = std::min(maxIndex, MaxCameraProbeCount);

#ifdef _WIN32
    const auto devices = WindowsCameraDeviceProvider::enumerate();
    const int count = std::min(
        boundedMaxIndex, static_cast<int>(devices.size()));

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
        discoverOpenCvBackend(
            static_cast<int>(backend), boundedMaxIndex, cameras);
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

    if (!capture_.isOpened() || !capture_.read(frame) || frame.empty())
    {
        frame.release();
        lastFrameCapturedAt_ = {};
        return false;
    }

    lastFrameCapturedAt_ = std::chrono::steady_clock::now();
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
    capture_.release();
    windowsCapture_.reset();
    cameraIndex_ = -1;
    backend_ = cv::CAP_ANY;
    width_ = 0;
    height_ = 0;
    lastFrameCapturedAt_ = {};
}
