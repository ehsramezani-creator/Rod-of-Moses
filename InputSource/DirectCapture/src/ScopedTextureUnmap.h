#pragma once

#include <d3d11.h>
#include <dxgi.h>

#include <utility>

namespace framecore::detail
{

// Releases a successfully mapped D3D resource on every scope exit.
// The guard is created only after Map reports success.
template <typename Context, typename Texture>
class ScopedTextureUnmap final
{
public:
    ScopedTextureUnmap(Context* context, Texture* texture) noexcept
        : context_(context), texture_(texture)
    {
    }

    ~ScopedTextureUnmap() noexcept
    {
        if (context_ && texture_)
            context_->Unmap(texture_, 0);
    }

    ScopedTextureUnmap(const ScopedTextureUnmap&) = delete;
    ScopedTextureUnmap& operator=(const ScopedTextureUnmap&) = delete;
    ScopedTextureUnmap(ScopedTextureUnmap&&) = delete;
    ScopedTextureUnmap& operator=(ScopedTextureUnmap&&) = delete;

private:
    Context* context_ = nullptr;
    Texture* texture_ = nullptr;
};

// Non-blocking staging-texture readback. A pending GPU copy is a normal
// retry condition, not a fatal source error and must never reach the CPU callback.
template <typename Context, typename Texture, typename MappedResource>
bool tryMapReadbackTexture(
    Context* context,
    Texture* texture,
    MappedResource* mapped)
{
    const HRESULT result = context->Map(
        texture,
        0,
        D3D11_MAP_READ,
        D3D11_MAP_FLAG_DO_NOT_WAIT,
        mapped);
    return result != DXGI_ERROR_WAS_STILL_DRAWING && SUCCEEDED(result);
}

// Shared injectable boundary for Map success/failure and mapped-resource use.
// The callback runs while the resource is mapped; Unmap is guaranteed on exit.
template <typename Context, typename Texture, typename MapOperation, typename MappedOperation>
bool withMappedTexture(
    Context* context,
    Texture* texture,
    MapOperation&& mapOperation,
    MappedOperation&& mappedOperation)
{
    if (!std::forward<MapOperation>(mapOperation)())
        return false;

    ScopedTextureUnmap<Context, Texture> unmap(context, texture);
    return static_cast<bool>(std::forward<MappedOperation>(mappedOperation)());
}

} // namespace framecore::detail
