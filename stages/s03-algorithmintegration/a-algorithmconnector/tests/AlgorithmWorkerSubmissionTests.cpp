#include "AlgorithmConnector/AlgorithmWorkerSubmission.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <memory>

namespace
{

void check(bool value)
{
    if (!value)
        std::abort();
}

class SubmissionTestConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    SubmissionTestConnector()
    {
        descriptor_.id = "submission.test";
        descriptor_.displayName = "Submission Test";
        descriptor_.acceptedPixelFormats = {adaptor::PixelFormat::BGR8};
        descriptor_.acceptedColorSpaces = {adaptor::ColorSpace::BGR};
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }
    bool initialize() override { return true; }
    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput&) override { return {}; }
    void shutdown() noexcept override {}
    algorithm_connector::AlgorithmStatus status() const noexcept override { return {}; }

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
};

std::shared_ptr<const adaptor::NormalizedFrame> makeFrame(
    std::uint64_t sequence,
    adaptor::PixelFormat format = adaptor::PixelFormat::BGR8,
    adaptor::ColorSpace color = adaptor::ColorSpace::BGR)
{
    auto frame = std::make_shared<adaptor::NormalizedFrame>();
    frame->image = cv::Mat(2, 2, CV_8UC3, cv::Scalar(0, 0, 0));
    frame->pixelFormat = format;
    frame->colorSpace = color;
    frame->sourceName = "WorkerSubmissionTest";
    frame->sequence = sequence;
    return frame;
}

void testFormatRejectionAndMetrics()
{
    auto connector = std::make_shared<SubmissionTestConnector>();
    algorithm_connector::AlgorithmWorker worker(connector, {}, {});
    const auto now = std::chrono::steady_clock::now();

    check(!algorithm_connector::submitFrameToWorker(
        worker, makeFrame(1, adaptor::PixelFormat::RGB8, adaptor::ColorSpace::RGB),
        now, 4));
    const auto metrics = worker.metrics.snapshot(
        worker.queue.highWaterMark(), worker.queue.size(), worker.queue.capacity());
    check(metrics.submitted == 1);
    check(metrics.rejected == 1);
    check(worker.queue.size() == 0);
}

void testTargetFpsAndGenerationStamping()
{
    auto connector = std::make_shared<SubmissionTestConnector>();
    algorithm_connector::AlgorithmWorkerConfig config;
    config.targetFps = 10.0;
    algorithm_connector::AlgorithmWorker worker(connector, config, {});
    const auto now = std::chrono::steady_clock::now();

    check(algorithm_connector::submitFrameToWorker(worker, makeFrame(2), now, 8));
    check(!algorithm_connector::submitFrameToWorker(
        worker, makeFrame(3), now + std::chrono::milliseconds(1), 8));

    algorithm_connector::AlgorithmInput input;
    check(worker.queue.tryPop(input));
    check(input.frame->sequence == 2);
    check(input.generation == 8);
    check(worker.metrics.snapshot(0, 0, 3).rejected == 1);
}

void testLatestQueueReplacementMetrics()
{
    auto connector = std::make_shared<SubmissionTestConnector>();
    algorithm_connector::AlgorithmWorkerConfig config;
    config.queueCapacity = 1;
    config.queuePolicy = algorithm_connector::AlgorithmQueuePolicy::Latest;
    algorithm_connector::AlgorithmWorker worker(connector, config, {});
    const auto now = std::chrono::steady_clock::now();

    check(algorithm_connector::submitFrameToWorker(worker, makeFrame(10), now, 2));
    check(algorithm_connector::submitFrameToWorker(
        worker, makeFrame(11), now + std::chrono::milliseconds(1), 2));

    algorithm_connector::AlgorithmInput input;
    check(worker.queue.tryPop(input));
    check(input.frame->sequence == 11);
    const auto metrics = worker.metrics.snapshot(1, 0, 1);
    check(metrics.enqueued == 2);
    check(metrics.replaced == 1);
}

} // namespace

int main()
{
    testFormatRejectionAndMetrics();
    testTargetFpsAndGenerationStamping();
    testLatestQueueReplacementMetrics();
    return 0;
}
