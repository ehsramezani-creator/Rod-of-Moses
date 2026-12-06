#pragma once

#ifdef _WIN32

#include "DirectDiagnostics.h"

#include <d3d11.h>
#include <winrt/base.h>

#include <array>
#include <cstddef>

namespace framecore
{

struct RawFrame;

// Owns the bounded staging-texture ring and GPU-to-CPU readback operations.
class DirectFrameReadback final
{
public:
    static constexpr std::size_t SlotCount = 3;

    DirectFrameReadback() = default;
    ~DirectFrameReadback() = default;

    DirectFrameReadback(const DirectFrameReadback&) = delete;
    DirectFrameReadback& operator=(const DirectFrameReadback&) = delete;

    bool ensureSlot(ID3D11Device* device, ID3D11Texture2D* sourceTexture,
                    std::size_t& slotIndex, DirectDiagnostics& diagnostics);
    void queueCopy(ID3D11DeviceContext* context, ID3D11Texture2D* sourceTexture,
                   std::size_t slotIndex, DirectDiagnostics& diagnostics);
    bool consumePending(ID3D11DeviceContext* context, RawFrame& frame,
                        DirectDiagnostics& diagnostics);
    void reset() noexcept;

private:
    struct Slot
    {
        winrt::com_ptr<ID3D11Texture2D> texture;
        UINT width = 0;
        UINT height = 0;
        bool pending = false;
    };

    bool consumeSlot(ID3D11DeviceContext* context, Slot& slot,
                     RawFrame& frame, DirectDiagnostics& diagnostics);

    std::array<Slot, SlotCount> slots_{};
};

} // namespace framecore

#endif // _WIN32
