#pragma once

#ifdef _WIN32

#include <d3d11.h>
#include <winrt/base.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

namespace framecore
{

// Owns the native D3D11 device/context and their WinRT projection.
class DirectDeviceManager final
{
public:
    DirectDeviceManager() = default;
    ~DirectDeviceManager() = default;

    DirectDeviceManager(const DirectDeviceManager&) = delete;
    DirectDeviceManager& operator=(const DirectDeviceManager&) = delete;

    void create();
    void reset() noexcept;

    ID3D11Device* nativeDevice() const noexcept;
    ID3D11DeviceContext* immediateContext() const noexcept;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice winrtDevice() const;

private:
    winrt::com_ptr<ID3D11Device> device_;
    winrt::com_ptr<ID3D11DeviceContext> context_;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice winrtDevice_{nullptr};
};

} // namespace framecore

#endif // _WIN32
