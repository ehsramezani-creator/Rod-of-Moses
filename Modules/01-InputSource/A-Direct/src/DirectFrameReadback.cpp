#include "DirectFrameReadback.h"
#include "FrameSource.h"
#include "ScopedTextureUnmap.h"

#ifdef _WIN32

#include <opencv2/core.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>

namespace framecore
{
namespace
{
bool copyMappedFrame(
    const D3D11_MAPPED_SUBRESOURCE& mapped,
    UINT width,
    UINT height,
    RawFrame& frame,
    DirectDiagnostics& diagnostics)
{
    const std::uint64_t minimumRowPitch =
        static_cast<std::uint64_t>(width) * 4U;
    if (!mapped.pData ||
        static_cast<std::uint64_t>(mapped.RowPitch) < minimumRowPitch)
    {
        diagnostics.lastError.store(E_UNEXPECTED, std::memory_order_relaxed);
        return false;
    }

    cv::Mat mappedBgra(
        static_cast<int>(height),
        static_cast<int>(width),
        CV_8UC4,
        mapped.pData,
        static_cast<std::size_t>(mapped.RowPitch));
    mappedBgra.copyTo(frame.image);
    if (frame.image.empty())
    {
        diagnostics.lastError.store(E_FAIL, std::memory_order_relaxed);
        return false;
    }

    frame.capturedAt = std::chrono::steady_clock::now();
    return true;
}
}

bool DirectFrameReadback::ensureSlot(
    ID3D11Device* device,
    ID3D11Texture2D* sourceTexture,
    std::size_t& slotIndex,
    DirectDiagnostics& diagnostics)
{
    if (!device || !sourceTexture)
    {
        diagnostics.lastError.store(E_INVALIDARG, std::memory_order_relaxed);
        return false;
    }

    const auto freeSlot = std::find_if(
        slots_.begin(), slots_.end(),
        [](const Slot& slot) { return !slot.pending; });
    if (freeSlot == slots_.end())
        return false;

    D3D11_TEXTURE2D_DESC description{};
    sourceTexture->GetDesc(&description);

    // RawFrame/OpenCV dimensions are signed int values. Reject unsupported
    // resources before narrowing the D3D dimensions or allocating a staging texture.
    if (description.Width == 0 ||
        description.Height == 0 ||
        description.Width > static_cast<UINT>(std::numeric_limits<int>::max()) ||
        description.Height > static_cast<UINT>(std::numeric_limits<int>::max()) ||
        description.Format != DXGI_FORMAT_B8G8R8A8_UNORM ||
        description.SampleDesc.Count != 1 ||
        description.MipLevels != 1 ||
        description.ArraySize != 1)
    {
        diagnostics.lastError.store(DXGI_ERROR_UNSUPPORTED, std::memory_order_relaxed);
        return false;
    }

    if (!freeSlot->texture ||
        freeSlot->width != description.Width ||
        freeSlot->height != description.Height)
    {
        freeSlot->texture = nullptr;
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        description.MiscFlags = 0;
        winrt::check_hresult(device->CreateTexture2D(
            &description, nullptr, freeSlot->texture.put()));
        freeSlot->width = description.Width;
        freeSlot->height = description.Height;
    }

    slotIndex = static_cast<std::size_t>(freeSlot - slots_.begin());
    return true;
}

void DirectFrameReadback::queueCopy(
    ID3D11DeviceContext* context,
    ID3D11Texture2D* sourceTexture,
    std::size_t slotIndex,
    DirectDiagnostics& diagnostics)
{
    if (!context || !sourceTexture || slotIndex >= slots_.size())
        throw winrt::hresult_invalid_argument();

    auto& slot = slots_[slotIndex];
    if (!slot.texture || slot.pending)
        throw winrt::hresult_error(E_ILLEGAL_METHOD_CALL);

    detail::ScopedOperationTimer timer(diagnostics.copyResource);
    context->CopyResource(slot.texture.get(), sourceTexture);
    slot.pending = true;
}

bool DirectFrameReadback::consumePending(
    ID3D11DeviceContext* context,
    RawFrame& frame,
    DirectDiagnostics& diagnostics)
{
    if (!context)
        return false;

    for (auto& slot : slots_)
    {
        if (slot.pending && slot.texture &&
            consumeSlot(context, slot, frame, diagnostics))
        {
            return true;
        }
    }

    return false;
}

bool DirectFrameReadback::consumeSlot(
    ID3D11DeviceContext* context,
    Slot& slot,
    RawFrame& frame,
    DirectDiagnostics& diagnostics)
{
    D3D11_MAPPED_SUBRESOURCE mapped{};
    HRESULT mapResult = E_FAIL;
    {
        detail::ScopedOperationTimer timer(diagnostics.readbackMap);
        mapResult = detail::tryMapReadbackTexture(
            context, slot.texture.get(), &mapped);
    }

    if (mapResult == DXGI_ERROR_WAS_STILL_DRAWING)
        return false;

    if (FAILED(mapResult))
    {
        diagnostics.lastError.store(mapResult, std::memory_order_relaxed);
        slot.pending = false;
        diagnostics.lastReadStage.store(9, std::memory_order_relaxed);
        return false;
    }

    bool produced = false;
    try
    {
        produced = detail::withMappedTexture(
            context,
            slot.texture.get(),
            [] { return true; },
            [&]
            {
                return copyMappedFrame(
                    mapped, slot.width, slot.height, frame, diagnostics);
            },
            &diagnostics.unmap);
    }
    catch (...)
    {
        // A failed conversion cannot safely be retried from this slot.
        slot.pending = false;
        throw;
    }

    slot.pending = false;
    if (produced)
    {
        diagnostics.lastReadStage.store(6, std::memory_order_relaxed);
        return true;
    }

    diagnostics.lastReadStage.store(10, std::memory_order_relaxed);
    return false;
}

void DirectFrameReadback::reset() noexcept
{
    for (auto& slot : slots_)
    {
        slot.texture = nullptr;
        slot.width = 0;
        slot.height = 0;
        slot.pending = false;
    }
}

} // namespace framecore

#endif // _WIN32
