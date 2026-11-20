#pragma once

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

} // namespace framecore::detail
