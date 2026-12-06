#include "DirectDeviceManager.h"

#ifdef _WIN32

#include <windows.graphics.directx.direct3d11.interop.h>
#include <dxgi.h>

namespace framecore
{

void DirectDeviceManager::create()
{
    reset();

    D3D_FEATURE_LEVEL featureLevel{};
    winrt::check_hresult(D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,
        0,
        D3D11_SDK_VERSION,
        device_.put(),
        &featureLevel,
        context_.put()));

    auto dxgiDevice = device_.as<IDXGIDevice>();
    winrt::com_ptr<IInspectable> inspectable;
    winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(
        dxgiDevice.get(),
        inspectable.put()));

    winrtDevice_ = inspectable.as<
        winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
}

void DirectDeviceManager::reset() noexcept
{
    winrtDevice_ = nullptr;
    context_ = nullptr;
    device_ = nullptr;
}

ID3D11Device* DirectDeviceManager::nativeDevice() const noexcept
{
    return device_.get();
}

ID3D11DeviceContext* DirectDeviceManager::immediateContext() const noexcept
{
    return context_.get();
}

winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice
DirectDeviceManager::winrtDevice() const
{
    return winrtDevice_;
}

} // namespace framecore

#endif // _WIN32
