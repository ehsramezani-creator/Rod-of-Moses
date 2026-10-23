#include "WebcamCapture.h"
#include "WindowsCameraDeviceProvider.h"

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio/registry.hpp>

#include <algorithm>
#include <cstring>
#include <utility>

#ifdef _WIN32
#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#endif

#ifdef _WIN32
struct WebcamCapture::WindowsCapture
{
    IMFMediaSource* mediaSource = nullptr;
    IMFSourceReader* reader = nullptr;
    bool ownsCom = false;
    bool mediaFoundationStarted = false;
    int width = 0;
    int height = 0;

    ~WindowsCapture() { close(); }

    void close()
    {
        if (reader)
        {
            reader->Release();
            reader = nullptr;
        }
        if (mediaSource)
        {
            mediaSource->Shutdown();
            mediaSource->Release();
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
            hr = attributes->SetGUID(
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);

        if (SUCCEEDED(hr))
        {
            const int wideLength = MultiByteToWideChar(
                CP_UTF8, 0, symbolicLink.c_str(), -1, nullptr, 0);
            if (wideLength <= 0)
                hr = E_INVALIDARG;
            else
            {
                std::wstring wideLink(static_cast<std::size_t>(wideLength), L'\0');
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

        // Allow Media Foundation to convert the camera's native output
        // format to the RGB32 format requested below. Many camera devices
        // expose MJPEG, YUY2, NV12, or other formats rather than RGB32.
        IMFAttributes* readerAttributes = nullptr;
        if (SUCCEEDED(hr))
            hr = MFCreateAttributes(&readerAttributes, 1);
        if (SUCCEEDED(hr))
            hr = readerAttributes->SetUINT32(
                MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        if (SUCCEEDED(hr))
            hr = MFCreateSourceReaderFromMediaSource(
                mediaSource, readerAttributes, &reader);
        if (readerAttributes)
            readerAttributes->Release();

        IMFMediaType* mediaType = nullptr;
        if (SUCCEEDED(hr))
            hr = MFCreateMediaType(&mediaType);
        if (SUCCEEDED(hr))
            hr = mediaType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(hr))
            hr = mediaType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        if (SUCCEEDED(hr))
            hr = reader->SetCurrentMediaType(
                MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, mediaType);
        if (mediaType)
            mediaType->Release();

        IMFMediaType* currentType = nullptr;
        if (SUCCEEDED(hr))
            hr = reader->GetCurrentMediaType(
                MF_SOURCE_READER_FIRST_VIDEO_STREAM, &currentType);
        UINT32 frameWidth = 0;
        UINT32 frameHeight = 0;
        if (SUCCEEDED(hr))
            hr = MFGetAttributeSize(
                currentType, MF_MT_FRAME_SIZE, &frameWidth, &frameHeight);
        if (currentType)
            currentType->Release();

        if (FAILED(hr) || frameWidth == 0 || frameHeight == 0)
        {
            close();
            return false;
        }

        width = static_cast<int>(frameWidth);
        height = static_cast<int>(frameHeight);
        return true;
    }

    bool read(cv::Mat& frame)
    {
        frame.release();
        if (!reader)
            return false;

        DWORD streamIndex = 0;
        DWORD flags = 0;
        LONGLONG timestamp = 0;
        IMFSample* sample = nullptr;
        HRESULT hr = reader->ReadSample(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM,
            0, &streamIndex, &flags, &timestamp, &sample);

        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR) ||
            (flags & MF_SOURCE_READERF_ENDOFSTREAM) || !sample)
        {
            if (sample)
                sample->Release();
            return false;
        }

        IMFMediaBuffer* buffer = nullptr;
        hr = sample->ConvertToContiguousBuffer(&buffer);
        sample->Release();
        if (FAILED(hr) || !buffer)
            return false;

        BYTE* bytes = nullptr;
        DWORD maxLength = 0;
        DWORD currentLength = 0;
        hr = buffer->Lock(&bytes, &maxLength, &currentLength);

        if (SUCCEEDED(hr) && bytes)
        {
            const std::size_t rowBytes =
                static_cast<std::size_t>(width) * 4U;
            const std::size_t required =
                rowBytes * static_cast<std::size_t>(height);

            if (currentLength >= required)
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
            buffer->Unlock();
        }

        buffer->Release();
        return !frame.empty();
    }
};
#else
struct WebcamCapture::WindowsCapture {};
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
        return windowsCapture_->reader != nullptr;
#endif
    return capture_.isOpened();
}

bool WebcamCapture::read(cv::Mat& frame)
{
#ifdef _WIN32
    if (windowsCapture_)
        return windowsCapture_->read(frame);
#endif

    if (!capture_.isOpened() || !capture_.read(frame) || frame.empty())
    {
        frame.release();
        return false;
    }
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

void WebcamCapture::release()
{
    capture_.release();
    windowsCapture_.reset();
    cameraIndex_ = -1;
    backend_ = cv::CAP_ANY;
    width_ = 0;
    height_ = 0;
}
