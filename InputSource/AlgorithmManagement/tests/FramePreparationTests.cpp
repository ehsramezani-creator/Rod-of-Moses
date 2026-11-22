#include "AlgorithmManagement/BaseFrameFactory.h"
#include "AlgorithmManagement/FramePreparationService.h"
#include "AlgorithmManagement/IFramePreparationBatch.h"
#include "AlgorithmManagement/PreparedFrame.h"

#include <opencv2/core.hpp>

#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <source_location>
#include <string>

namespace
{
using namespace algorithm_management;

void check(bool value, const std::source_location location = std::source_location::current())
{
    if (!value)
    {
        std::fprintf(stderr, "[FAIL] Assertion failed at %s:%u\n",
                     location.file_name(), location.line());
        std::fflush(stderr);
        std::abort();
    }
}

framecore::StandardFrame makeFrame(int width = 4, int height = 2)
{
    framecore::StandardFrame frame;
    frame.image = cv::Mat(height, width, CV_8UC3, cv::Scalar(0, 0, 255));
    frame.sourceName = "synthetic";
    frame.sequence = 42;
    frame.capturedAt = std::chrono::steady_clock::now();
    frame.standardizedAt = std::chrono::steady_clock::now();
    return frame;
}

framecore::SourceDescriptor makeDescriptor()
{
    framecore::SourceDescriptor descriptor;
    descriptor.displayName = "Synthetic source";
    descriptor.sourceKind = framecore::SourceKind::RecordedFile;
    descriptor.connectionKind = framecore::ConnectionKind::File;
    return descriptor;
}

std::shared_ptr<const BaseFrame> makeBase(framecore::StandardFrame& frame)
{
    auto result = BaseFrameFactory::create(frame, makeDescriptor(), 7);
    check(result.isSuccess());
    return result.frame;
}

void testBaseFrameOwnsIndependentPixelsAndMetadata()
{
    auto source = makeFrame();
    const auto expected = source.image.at<cv::Vec3b>(0, 0);
    auto result = BaseFrameFactory::create(source, makeDescriptor(), 7);
    check(result.isSuccess());
    source.image.setTo(cv::Scalar(0, 255, 0));

    check(result.frame->width() == 4 && result.frame->height() == 2);
    check(result.frame->rowStrideBytes() == 12);
    check(result.frame->generation() == 7 && result.frame->sequence() == 42);
    check(result.frame->sourceName() == "synthetic");
    check(result.frame->sourceDescriptor().displayName == "Synthetic source");
    check(result.frame->data()[0] == expected[0]);
    check(result.frame->data()[1] == expected[1]);
    check(result.frame->data()[2] == expected[2]);
}

void testBaseFrameAllocationLimit()
{
    auto source = makeFrame();
    BaseFrameCreationLimits limits;
    limits.maxDimension = 3;
    const auto result = BaseFrameFactory::create(
        source, makeDescriptor(), 7, limits);
    check(!result.isSuccess());
    check(result.error == BaseFrameCreationErrorCode::ResourceLimitExceeded);
}

void testGrayConversionAndRoi()
{
    auto source = makeFrame();
    auto batch = FramePreparationService{}.beginBatch(makeBase(source));
    FramePreparationRequest request;
    request.outputFormat = PixelFormat::GRAY8;
    request.roi = RectI{1, 0, 2, 2};
    auto result = batch->prepare(request);
    check(result.isSuccess());
    check(result.frame->width() == 2 && result.frame->height() == 2);
    check(result.frame->pixelFormat() == PixelFormat::GRAY8);
    check(result.frame->data()[0] == 76);
}

void testStretchAndCoordinateMapping()
{
    auto source = makeFrame();
    auto batch = FramePreparationService{}.beginBatch(makeBase(source));
    FramePreparationRequest request;
    request.roi = RectI{1, 0, 2, 2};
    request.targetSize = SizeI{4, 4};
    request.resizePolicy = ResizePolicy::Stretch;
    request.interpolation = Interpolation::Nearest;
    auto result = batch->prepare(request);
    check(result.isSuccess());
    check(result.frame->width() == 4 && result.frame->height() == 4);
    const auto mapped = result.frame->coordinateMapping().toBaseFrame(PointD{2.0, 2.0});
    check(mapped.has_value());
    check(mapped->x == 2.0 && mapped->y == 1.0);
}

void testFitPaddingAndPaddingPoint()
{
    auto source = makeFrame();
    auto batch = FramePreparationService{}.beginBatch(makeBase(source));
    FramePreparationRequest request;
    request.targetSize = SizeI{4, 4};
    request.resizePolicy = ResizePolicy::FitWithPadding;
    request.interpolation = Interpolation::Nearest;
    auto result = batch->prepare(request);
    check(result.isSuccess());
    check(result.frame->width() == 4 && result.frame->height() == 4);
    check(result.frame->coordinateMapping().padTop() == 1);
    check(result.frame->data()[0] == 0);
    check(!result.frame->coordinateMapping().toBaseFrame(PointD{2.0, 0.5}).has_value());
    const auto mapped = result.frame->coordinateMapping().toBaseFrame(PointD{2.0, 2.0});
    check(mapped.has_value() && mapped->x == 2.0 && mapped->y == 1.0);
}

void testBatchCacheAndFailureIsolation()
{
    auto source = makeFrame();
    auto batch = FramePreparationService{}.beginBatch(makeBase(source));
    FramePreparationRequest request;
    auto first = batch->prepare(request);
    auto second = batch->prepare(request);
    check(first.isSuccess() && second.isSuccess());
    check(first.frame == second.frame);
    const auto cacheMetrics = batch->metrics();
    check(cacheMetrics.cachedEntries == 1);
    check(cacheMetrics.reservedOutputBytes == 24);
    check(cacheMetrics.cacheHits == 1 && cacheMetrics.cacheMisses == 1);
    check(cacheMetrics.uncachedRequests == 0);

    FramePreparationRequest invalid;
    invalid.roi = RectI{-1, 0, 2, 2};
    check(!batch->prepare(invalid).isSuccess());
    check(batch->prepare(request).isSuccess());

    auto anotherBatch = FramePreparationService{}.beginBatch(makeBase(source));
    auto third = anotherBatch->prepare(request);
    check(third.isSuccess() && third.frame != first.frame);
}

void testConfiguredResourceAndCacheLimits()
{
    auto source = makeFrame();

    FramePreparationLimits limits;
    limits.maxOutputDimension = 2;
    FramePreparationService limitedService(limits);
    auto limitedBatch = limitedService.beginBatch(makeBase(source));
    FramePreparationRequest oversized;
    oversized.targetSize = SizeI{4, 4};
    oversized.resizePolicy = ResizePolicy::Stretch;
    oversized.interpolation = Interpolation::Nearest;
    const auto rejected = limitedBatch->prepare(oversized);
    check(!rejected.isSuccess());
    check(rejected.error.code == FramePreparationErrorCode::ResourceLimitExceeded);

    limits = {};
    limits.maxCacheEntries = 1;
    FramePreparationService boundedCacheService(limits);
    auto boundedBatch = boundedCacheService.beginBatch(makeBase(source));
    FramePreparationRequest firstRequest;
    check(boundedBatch->prepare(firstRequest).isSuccess());

    FramePreparationRequest uncachedRequest;
    uncachedRequest.outputFormat = PixelFormat::GRAY8;
    const auto second = boundedBatch->prepare(uncachedRequest);
    const auto third = boundedBatch->prepare(uncachedRequest);
    check(second.isSuccess() && third.isSuccess());
    check(second.frame != third.frame);
    const auto metrics = boundedBatch->metrics();
    check(metrics.cachedEntries == 1);
    check(metrics.reservedOutputBytes == 24);
    check(metrics.cacheHits == 0 && metrics.cacheMisses == 3);
    check(metrics.uncachedRequests == 2);
}

void testCacheByteBudgetDisablesRetention()
{
    auto source = makeFrame();
    FramePreparationLimits limits;
    limits.maxCacheBytes = 1;
    FramePreparationService service(limits);
    auto batch = service.beginBatch(makeBase(source));
    FramePreparationRequest request;
    const auto first = batch->prepare(request);
    const auto second = batch->prepare(request);
    check(first.isSuccess() && second.isSuccess());
    check(first.frame != second.frame);
    const auto metrics = batch->metrics();
    check(metrics.cachedEntries == 0);
    check(metrics.reservedOutputBytes == 0);
    check(metrics.cacheHits == 0 && metrics.cacheMisses == 2);
    check(metrics.uncachedRequests == 2);
}

void testConcurrentEquivalentRequestsShareResult()
{
    auto source = makeFrame();
    auto batch = FramePreparationService{}.beginBatch(makeBase(source));
    FramePreparationRequest request;
    auto a = std::async(std::launch::async, [&] { return batch->prepare(request); });
    auto b = std::async(std::launch::async, [&] { return batch->prepare(request); });
    const auto first = a.get();
    const auto second = b.get();
    check(first.isSuccess() && second.isSuccess());
    check(first.frame == second.frame);
    const auto metrics = batch->metrics();
    check(metrics.cachedEntries == 1);
    check(metrics.cacheHits == 1 && metrics.cacheMisses == 1);
}

template <typename Test>
void runTest(const char* name, Test test)
{
    std::fprintf(stderr, "[ RUN  ] %s\n", name);
    std::fflush(stderr);
    test();
    std::fprintf(stderr, "[ PASS ] %s\n", name);
    std::fflush(stderr);
}

} // namespace

int main()
{
    runTest("BaseFrame ownership and metadata", testBaseFrameOwnsIndependentPixelsAndMetadata);
    runTest("BaseFrame allocation limit", testBaseFrameAllocationLimit);
    runTest("Gray conversion and ROI", testGrayConversionAndRoi);
    runTest("Stretch and coordinate mapping", testStretchAndCoordinateMapping);
    runTest("Fit padding and padding point", testFitPaddingAndPaddingPoint);
    runTest("Batch cache and failure isolation", testBatchCacheAndFailureIsolation);
    runTest("Configured resource and cache limits", testConfiguredResourceAndCacheLimits);
    runTest("Cache byte budget disables retention", testCacheByteBudgetDisablesRetention);
    runTest("Concurrent equivalent requests", testConcurrentEquivalentRequestsShareResult);
    return 0;
}
