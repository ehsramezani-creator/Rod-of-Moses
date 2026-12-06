#include "WindowsCameraDeviceProvider.h"

#ifdef _WIN32

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mferror.h>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace
{
    class ComPointerArray
    {
    public:
        ComPointerArray(IMFActivate** values, UINT32 count)
            : values_(values),
              count_(count)
        {
        }

        ~ComPointerArray()
        {
            if (!values_)
                return;

            // Release every COM activation, including entries beyond the
            // bounded number of devices inspected by this provider.
            for (UINT32 index = 0; index < count_; ++index)
            {
                if (values_[index])
                    values_[index]->Release();
            }
            CoTaskMemFree(values_);
        }

        ComPointerArray(const ComPointerArray&) = delete;
        ComPointerArray& operator=(const ComPointerArray&) = delete;

    private:
        IMFActivate** values_;
        UINT32 count_;
    };

    class MfSession
    {
    public:
        MfSession()
        {
            const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            ownsCom_ = (comResult == S_OK || comResult == S_FALSE);

            if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE)
                return;

            const HRESULT startupResult = MFStartup(MF_VERSION, MFSTARTUP_FULL);
            started_ = SUCCEEDED(startupResult);
        }

        ~MfSession()
        {
            if (started_)
            {
                const HRESULT shutdownResult = MFShutdown();
                if (FAILED(shutdownResult))
                    OutputDebugStringA("A-Webcam: MFShutdown during enumeration failed.\n");
            }

            if (ownsCom_)
                CoUninitialize();
        }

        [[nodiscard]] bool valid() const { return started_; }

    private:
        bool ownsCom_ = false;
        bool started_ = false;
    };

    std::string toUtf8(const wchar_t* text, UINT length)
    {
        if (!text || length == 0)
            return {};

        const int required = WideCharToMultiByte(
            CP_UTF8, 0, text, static_cast<int>(length),
            nullptr, 0, nullptr, nullptr);

        if (required <= 0)
            return {};

        std::string result(static_cast<std::size_t>(required), '\0');
        const int written = WideCharToMultiByte(
            CP_UTF8, 0, text, static_cast<int>(length),
            result.data(), required, nullptr, nullptr);

        if (written != required)
            return {};

        return result;
    }

    struct CoTaskMemDeleter
    {
        void operator()(wchar_t* value) const noexcept
        {
            if (value)
                CoTaskMemFree(value);
        }
    };

    std::string readAttribute(IMFActivate* device, REFGUID key)
    {
        if (!device)
            return {};

        wchar_t* rawValue = nullptr;
        UINT32 length = 0;
        const HRESULT result = device->GetAllocatedString(key, &rawValue, &length);
        std::unique_ptr<wchar_t, CoTaskMemDeleter> value(rawValue);
        if (FAILED(result) || !value)
            return {};

        return toUtf8(value.get(), length);
    }
}

#endif

std::vector<WindowsCameraDeviceProvider::Device>
WindowsCameraDeviceProvider::enumerate()
{
    std::vector<Device> devices;

#ifdef _WIN32
    MfSession session;
    if (!session.valid())
        return devices;

    IMFAttributes* attributes = nullptr;
    const HRESULT createResult = MFCreateAttributes(&attributes, 1);
    if (FAILED(createResult) || !attributes)
    {
        if (attributes)
            attributes->Release();
        return devices;
    }

    const HRESULT setResult = attributes->SetGUID(
        MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
        MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);

    IMFActivate** activations = nullptr;
    UINT32 count = 0;
    const HRESULT enumResult = SUCCEEDED(setResult)
        ? MFEnumDeviceSources(attributes, &activations, &count)
        : E_FAIL;

    attributes->Release();

    if (!activations)
        return devices;

    ComPointerArray activationArray(activations, count);
    if (FAILED(enumResult))
        return devices;

    constexpr UINT32 MaxEnumeratedDevices = 64U;
    const UINT32 boundedCount = std::min(count, MaxEnumeratedDevices);

    for (UINT32 i = 0; i < boundedCount; ++i)
    {
        if (!activations[i])
            continue;

        Device device;
        device.displayName = readAttribute(
            activations[i], MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME);
        device.symbolicLink = readAttribute(
            activations[i],
            MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK);

        if (!device.symbolicLink.empty())
        {
            if (device.displayName.empty())
                device.displayName = "Camera device";

            devices.push_back(std::move(device));
        }

    }
#endif

    return devices;
}
