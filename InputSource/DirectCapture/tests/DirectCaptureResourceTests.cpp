#include "ScopedTextureUnmap.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace
{

struct FakeTexture
{
};

struct FakeMappedResource
{
};

struct FakeContext
{
    bool mapResult = true;
    int mapCalls = 0;
    int unmapCalls = 0;
    FakeTexture* lastTexture = nullptr;
    unsigned lastSubresource = 99;

    bool Map(FakeTexture*, unsigned, FakeMappedResource*) noexcept
    {
        ++mapCalls;
        return mapResult;
    }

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

void testSuccessfulMapRunsOperationAndUnmapsExactlyOnce()
{
    FakeContext context;
    FakeTexture texture;
    FakeMappedResource mapped;
    bool operationCalled = false;

    const bool result = framecore::detail::withMappedTexture(
        &context,
        &texture,
        [&] { return context.Map(&texture, 0, &mapped); },
        [&]
        {
            operationCalled = true;
            return true;
        });

    expect(result, "successful Map and mapped operation report success");
    expect(context.mapCalls == 1, "Map is called exactly once");
    expect(operationCalled, "mapped operation runs after successful Map");
    expect(context.unmapCalls == 1, "successful mapping is unmapped exactly once");
    expect(context.lastTexture == &texture, "the mapped texture is released");
    expect(context.lastSubresource == 0, "the mapped subresource is released");
}

void testFailedMapDoesNotRunOperationOrUnmap()
{
    FakeContext context;
    context.mapResult = false;
    FakeTexture texture;
    FakeMappedResource mapped;
    bool operationCalled = false;

    const bool result = framecore::detail::withMappedTexture(
        &context,
        &texture,
        [&] { return context.Map(&texture, 0, &mapped); },
        [&]
        {
            operationCalled = true;
            return true;
        });

    expect(!result, "failed Map reports failure");
    expect(context.mapCalls == 1, "failed Map is attempted exactly once");
    expect(!operationCalled, "mapped operation is not run after failed Map");
    expect(context.unmapCalls == 0, "failed Map is not followed by Unmap");
}

void testMappedOperationExceptionStillUnmaps()
{
    FakeContext context;
    FakeTexture texture;
    FakeMappedResource mapped;
    bool caught = false;

    try
    {
        framecore::detail::withMappedTexture(
            &context,
            &texture,
            [&] { return context.Map(&texture, 0, &mapped); },
            []
            {
                throw std::runtime_error("simulated image clone allocation failure");
                return false;
            });
    }
    catch (const std::runtime_error&)
    {
        caught = true;
    }

    expect(caught, "mapped-operation exception reaches caller");
    expect(context.mapCalls == 1, "Map is called before mapped operation");
    expect(context.unmapCalls == 1, "exception path still unmaps exactly once");
}

} // namespace

int main()
{
    testSuccessfulMapRunsOperationAndUnmapsExactlyOnce();
    testFailedMapDoesNotRunOperationOrUnmap();
    testMappedOperationExceptionStillUnmaps();

    std::cout << "All DirectCapture resource tests passed.\n";
    return EXIT_SUCCESS;
}
