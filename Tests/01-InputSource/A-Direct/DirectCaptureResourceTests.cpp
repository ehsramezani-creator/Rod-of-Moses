#include "ScopedTextureUnmap.h"
#include "OperationTiming.h"

#include <dxgi.h>

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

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
    HRESULT readbackMapResult = S_OK;
    int mapCalls = 0;
    int readbackMapCalls = 0;
    D3D11_MAP lastMapType = static_cast<D3D11_MAP>(-1);
    UINT lastMapFlags = 0;
    int unmapCalls = 0;
    FakeTexture* lastTexture = nullptr;
    unsigned lastSubresource = 99;

    bool Map(FakeTexture*, unsigned, FakeMappedResource*) noexcept
    {
        ++mapCalls;
        return mapResult;
    }

    HRESULT Map(FakeTexture*, UINT, D3D11_MAP mapType, UINT mapFlags,
                FakeMappedResource*) noexcept
    {
        ++readbackMapCalls;
        lastMapType = mapType;
        lastMapFlags = mapFlags;
        return readbackMapResult;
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

void testOperationTimingRetainsMaximumDuration()
{
    framecore::detail::OperationTiming timing;
    framecore::detail::recordOperationDuration(timing, 900);
    framecore::detail::recordOperationDuration(timing, 100);
    framecore::detail::recordOperationDuration(timing, 1700);

    expect(timing.calls.load(std::memory_order_relaxed) == 3,
           "operation timing counts every completed measurement");
    expect(timing.maxDurationNanoseconds.load(std::memory_order_relaxed) == 1700,
           "operation timing retains the maximum duration");
}

void testOperationTimingMaximumIsThreadSafe()
{
    framecore::detail::OperationTiming timing;
    std::vector<std::thread> workers;
    for (std::uint64_t worker = 1; worker <= 8; ++worker)
    {
        workers.emplace_back([&timing, worker]
        {
            for (std::uint64_t sample = 0; sample < 1000; ++sample)
                framecore::detail::recordOperationDuration(
                    timing, worker * 1000 + sample);
        });
    }

    for (auto& worker : workers)
        worker.join();

    expect(timing.calls.load(std::memory_order_relaxed) == 8000,
           "concurrent operation timing counts every sample");
    expect(timing.maxDurationNanoseconds.load(std::memory_order_relaxed) == 8999,
           "concurrent operation timing retains the global maximum");
}

void testReadbackMapUsesDoNotWaitAndAcceptsReadyTexture()
{
    FakeContext context;
    FakeTexture texture;
    FakeMappedResource mapped;
    bool operationCalled = false;

    const HRESULT ready = framecore::detail::tryMapReadbackTexture(
        &context, &texture, &mapped);
    const bool result = framecore::detail::withMappedTexture(
        &context,
        &texture,
        [&] { return SUCCEEDED(ready); },
        [&]
        {
            operationCalled = true;
            return true;
        });

    expect(ready == S_OK, "ready readback preserves the successful HRESULT");
    expect(result, "ready readback texture is accepted");
    expect(context.readbackMapCalls == 1, "readback Map is attempted exactly once");
    expect(context.lastMapType == D3D11_MAP_READ, "readback Map requests CPU read access");
    expect(context.lastMapFlags == D3D11_MAP_FLAG_DO_NOT_WAIT,
           "readback Map never waits for the GPU copy");
    expect(operationCalled, "mapped operation runs when readback is ready");
    expect(context.unmapCalls == 1, "ready readback is unmapped exactly once");
}

void testPendingGpuCopyIsRetryableAndNeverUnmapped()
{
    FakeContext context;
    context.readbackMapResult = DXGI_ERROR_WAS_STILL_DRAWING;
    FakeTexture texture;
    FakeMappedResource mapped;
    bool operationCalled = false;

    const HRESULT mapResult = framecore::detail::tryMapReadbackTexture(
        &context, &texture, &mapped);
    const bool result = framecore::detail::withMappedTexture(
        &context,
        &texture,
        [&] { return SUCCEEDED(mapResult); },
        [&]
        {
            operationCalled = true;
            return true;
        });

    expect(mapResult == DXGI_ERROR_WAS_STILL_DRAWING,
           "pending GPU copy preserves DXGI_ERROR_WAS_STILL_DRAWING");
    expect(!result, "pending GPU copy is reported as a non-blocking miss");
    expect(context.readbackMapCalls == 1, "pending readback is attempted once");
    expect(!operationCalled, "CPU mapped operation is skipped while GPU copy is pending");
    expect(context.unmapCalls == 0, "pending readback is never unmapped");
}

void testFailedReadbackMapIsRejected()
{
    FakeContext context;
    context.readbackMapResult = E_FAIL;
    FakeTexture texture;
    FakeMappedResource mapped;

    const HRESULT mapResult = framecore::detail::tryMapReadbackTexture(
        &context, &texture, &mapped);

    expect(mapResult == E_FAIL, "failed readback preserves the original HRESULT");
    expect(FAILED(mapResult), "failed readback Map is rejected");
    expect(context.readbackMapCalls == 1, "failed readback is attempted once");
    expect(context.unmapCalls == 0, "failed readback is not unmapped");
}

void testSuccessfulMapRunsOperationAndUnmapsExactlyOnce()
{
    FakeContext context;
    FakeTexture texture;
    FakeMappedResource mapped;
    framecore::detail::OperationTiming unmapTiming;
    bool operationCalled = false;

    const bool result = framecore::detail::withMappedTexture(
        &context,
        &texture,
        [&] { return context.Map(&texture, 0, &mapped); },
        [&]
        {
            operationCalled = true;
            return true;
        },
        &unmapTiming);

    expect(result, "successful Map and mapped operation report success");
    expect(context.mapCalls == 1, "Map is called exactly once");
    expect(operationCalled, "mapped operation runs after successful Map");
    expect(context.unmapCalls == 1, "successful mapping is unmapped exactly once");
    expect(context.lastTexture == &texture, "the mapped texture is released");
    expect(context.lastSubresource == 0, "the mapped subresource is released");
    expect(unmapTiming.calls.load(std::memory_order_relaxed) == 1,
           "Unmap timing records the release operation");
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
    framecore::detail::OperationTiming unmapTiming;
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
            },
            &unmapTiming);
    }
    catch (const std::runtime_error&)
    {
        caught = true;
    }

    expect(caught, "mapped-operation exception reaches caller");
    expect(context.mapCalls == 1, "Map is called before mapped operation");
    expect(context.unmapCalls == 1, "exception path still unmaps exactly once");
    expect(unmapTiming.calls.load(std::memory_order_relaxed) == 1,
           "exception path records Unmap timing");
}

} // namespace

int main()
{
    testOperationTimingRetainsMaximumDuration();
    testOperationTimingMaximumIsThreadSafe();
    testReadbackMapUsesDoNotWaitAndAcceptsReadyTexture();
    testPendingGpuCopyIsRetryableAndNeverUnmapped();
    testFailedReadbackMapIsRejected();
    testSuccessfulMapRunsOperationAndUnmapsExactlyOnce();
    testFailedMapDoesNotRunOperationOrUnmap();
    testMappedOperationExceptionStillUnmaps();

    std::cout << "All DirectCapture resource tests passed.\n";
    return EXIT_SUCCESS;
}
