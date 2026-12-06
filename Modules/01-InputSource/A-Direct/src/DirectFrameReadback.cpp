#include "DirectFrameReadback.h"
#include "FrameSource.h"
#include "ScopedTextureUnmap.h"

#ifdef _WIN32

#include <opencv2/core.hpp>

#include <algorithm>
#include <chrono>

namespace framecore
{

bool DirectFrameReadback::ensureSlot(
    ID3D11Device* device,
    ID3D11Texture2D* sourceTexture,
    std::size_t& slotIndex)
{
    if (!device || !sourceTexture)
        return false;

    const auto freeSlot = std::find_if(
        slots_.begin(), slots_.end(),
        [](const Slot& slot) { return !slot.pending; });
    if (freeSlot == slots_.end())
        return false;

    D3D11_TEXTURE2D_DESC description{};
    sourceTexture->GetDesc(&description);
    if (description.Width == 0 || description.Height == 0)
        return false;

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
        if (!slot.pending || !slot.texture)
            continue;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        HRESULT mapResult = E_FAIL;
        {
            detail::ScopedOperationTimer timer(diagnostics.readbackMap);
            mapResult = detail::tryMapReadbackTexture(
                context, slot.texture.get(), &mapped);
        }
        diagnostics.lastError.store(mapResult, std::memory_order_relaxed);

        if (mapResult == DXGI_ERROR_WAS_STILL_DRAWING)
            continue;

        if (FAILED(mapResult))
        {
            slot.pending = false;
            diagnostics.lastReadStage.store(9, std::memory_order_relaxed);
            continue;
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
                    cv::Mat mappedBgra(
                        static_cast<int>(slot.height),
                        static_cast<int>(slot.width),
                        CV_8UC4,
                        mapped.pData,
                        static_cast<std::size_t>(mapped.RowPitch));
                    mappedBgra.copyTo(frame.image);
                    if (frame.image.empty())
                        return false;

                    frame.capturedAt = std::chrono::steady_clock::now();
                    return true;
                },
                &diagnostics.unmap);
        }
        catch (...)
        {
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
    }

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
