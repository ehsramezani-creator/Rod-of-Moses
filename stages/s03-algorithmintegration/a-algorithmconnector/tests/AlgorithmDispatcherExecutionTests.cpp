#include "AlgorithmConnector/AlgorithmDispatcher.h"

#include <chrono>
#include <cstdlib>
#include <future>
#include <memory>

namespace
{
void check(bool value)
{
    if (!value) std::abort();
}

class MetadataConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    MetadataConnector()
    {
        descriptor_.id = "test.metadata";
        descriptor_.displayName = "Metadata test";
        descriptor_.acceptedPixelFormats = {rod::contracts::s02s03::PixelFormatV1::BGR8};
        descriptor_.acceptedColorSpaces = {rod::contracts::s02s03::ColorSpaceV1::BGR};
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }
    bool initialize() override { return true; }
    void shutdown() noexcept override {}
    algorithm_connector::AlgorithmStatus status() const noexcept override { return {}; }

    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput&) override
    {
        algorithm_connector::AlgorithmExecution execution;
        execution.result.succeeded = true;
        execution.result.algorithmId = "connector-value";
        execution.result.inputSequence = 999;
        execution.result.generation = 999;
        return execution;
    }

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
};

void testDispatcherOwnsCorrelationMetadata()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    std::promise<algorithm_connector::AlgorithmExecution> delivered;
    auto received = delivered.get_future();
    dispatcher.setResultHandler([&](const algorithm_connector::AlgorithmExecution& value)
    {
        delivered.set_value(value);
    });
    check(dispatcher.addConnector(std::make_shared<MetadataConnector>()));
    check(dispatcher.start());
    const auto generation = dispatcher.beginSourceSession();

    auto frame = std::make_shared<rod::contracts::s02s03::FrameV1>();
    frame->image = cv::Mat(2, 2, CV_8UC3, cv::Scalar(0, 0, 0));
    frame->pixelFormat = rod::contracts::s02s03::PixelFormatV1::BGR8;
    frame->colorSpace = rod::contracts::s02s03::ColorSpaceV1::BGR;
    frame->sessionId = "ExecutionMetadataTest";
    frame->sequence = 42;
    frame->capturedAt = std::chrono::steady_clock::time_point{} +
                        std::chrono::milliseconds(123);

    check(dispatcher.submit(frame) == 1);
    check(received.wait_for(std::chrono::seconds(2)) == std::future_status::ready);
    const auto execution = received.get();
    check(execution.result.succeeded);
    check(execution.result.algorithmId == "test.metadata");
    check(execution.result.inputSequence == 42);
    check(execution.result.generation == generation);
    check(execution.result.capturedAt == frame->capturedAt);
    dispatcher.stop();
}
} // namespace

int main()
{
    testDispatcherOwnsCorrelationMetadata();
    return 0;
}
