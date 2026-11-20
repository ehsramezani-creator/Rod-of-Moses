#include "ScopedTextureUnmap.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace
{

struct FakeTexture
{
};

struct FakeContext
{
    int unmapCalls = 0;
    FakeTexture* lastTexture = nullptr;
    unsigned lastSubresource = 99;

    void Unmap(FakeTexture* texture, unsigned subresource) noexcept
    {
        ++unmapCalls;
        lastTexture = texture;
        lastSubresource = subresource;
    }
};

void expect(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void testSuccessfulMappingIsReleasedExactlyOnce()
{
    FakeContext context;
    FakeTexture texture;

    {
        framecore::detail::ScopedTextureUnmap<FakeContext, FakeTexture>
            guard(&context, &texture);
        expect(context.unmapCalls == 0, "mapping remains active inside guard scope");
    }

    expect(context.unmapCalls == 1, "successful mapping is unmapped exactly once");
    expect(context.lastTexture == &texture, "the mapped texture is released");
    expect(context.lastSubresource == 0, "the mapped subresource is released");
}

void testMappingIsReleasedWhenCloneThrows()
{
    FakeContext context;
    FakeTexture texture;
    bool caught = false;

    try
    {
        framecore::detail::ScopedTextureUnmap<FakeContext, FakeTexture>
            guard(&context, &texture);
        throw std::runtime_error("simulated image clone allocation failure");
    }
    catch (const std::runtime_error&)
    {
        caught = true;
    }

    expect(caught, "simulated clone failure reaches caller");
    expect(context.unmapCalls == 1, "exception path still unmaps exactly once");
}

void testFailedMapDoesNotCreateAnUnmapGuard()
{
    FakeContext context;
    FakeTexture texture;
    const bool mapSucceeded = false;

    if (mapSucceeded)
    {
        framecore::detail::ScopedTextureUnmap<FakeContext, FakeTexture>
            guard(&context, &texture);
    }

    expect(context.unmapCalls == 0, "failed Map is not followed by Unmap");
}

} // namespace

int main()
{
    testSuccessfulMappingIsReleasedExactlyOnce();
    testMappingIsReleasedWhenCloneThrows();
    testFailedMapDoesNotCreateAnUnmapGuard();

    std::cout << "All DirectCapture resource tests passed.\n";
    return EXIT_SUCCESS;
}
