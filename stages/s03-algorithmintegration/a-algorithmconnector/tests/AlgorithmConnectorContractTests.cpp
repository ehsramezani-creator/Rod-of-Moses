#include "AlgorithmConnector/IAlgorithmConnector.h"

#include <cstdlib>
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{

void check(bool condition)
{
    if (!condition)
        std::abort();
}

class FakeConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    FakeConnector()
    {
        descriptor_.id = "fake.detector";
        descriptor_.displayName = "Fake Detector";
        descriptor_.version = "1.0";
        descriptor_.acceptedPixelFormats = {rod::contracts::s02s03::PixelFormatV1::BGR8};
        descriptor_.acceptedColorSpaces = {rod::contracts::s02s03::ColorSpaceV1::BGR};
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }

    bool initialize() override
    {
        status_.state = algorithm_connector::AlgorithmState::Ready;
        status_.message = "Ready";
        return true;
    }

    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input) override
    {
        algorithm_connector::AlgorithmExecution execution;
        auto& result = execution.result;
        result.algorithmId = descriptor_.id;

        if (!input.isValid())
        {
            result.message = "Invalid input";
            return execution;
        }

        result.succeeded = true;
        result.inputSequence = input.frame->sequence;
        result.startedAt = std::chrono::steady_clock::now();
        result.completedAt = result.startedAt;
        result.message = "Processed";
        status_.state = algorithm_connector::AlgorithmState::Running;
        status_.message = "Processing completed";
        return execution;
    }

    void shutdown() noexcept override
    {
        status_.state = algorithm_connector::AlgorithmState::Stopped;
        status_.message = "Stopped";
    }

    algorithm_connector::AlgorithmStatus status() const noexcept override
    {
        return status_;
    }

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
    algorithm_connector::AlgorithmStatus status_;
};

std::shared_ptr<const rod::contracts::s02s03::FrameV1> makeValidFrame()
{
    auto frame = std::make_shared<rod::contracts::s02s03::FrameV1>();
    frame->image = cv::Mat(2, 2, CV_8UC3, cv::Scalar(0, 0, 0));
    frame->pixelFormat = rod::contracts::s02s03::PixelFormatV1::BGR8;
    frame->colorSpace = rod::contracts::s02s03::ColorSpaceV1::BGR;
    frame->sessionId = "ContractTest";
    frame->sequence = 42;
    return frame;
}

void testDescriptorAndCapabilities()
{
    FakeConnector connector;
    const auto& descriptor = connector.descriptor();

    check(descriptor.isValid());
    check(descriptor.id == "fake.detector");
    check(descriptor.accepts(rod::contracts::s02s03::PixelFormatV1::BGR8, rod::contracts::s02s03::ColorSpaceV1::BGR));
    check(!descriptor.accepts(rod::contracts::s02s03::PixelFormatV1::RGB8, rod::contracts::s02s03::ColorSpaceV1::RGB));
}

void testInputAndResultContract()
{
    FakeConnector connector;
    check(connector.initialize());
    check(connector.status().state == algorithm_connector::AlgorithmState::Ready);

    algorithm_connector::AlgorithmInput input;
    input.frame = makeValidFrame();
    input.deliveredAt = std::chrono::steady_clock::now();

    check(input.isValid());

    const auto execution = connector.process(input);
    check(execution.result.succeeded);
    check(execution.result.algorithmId == "fake.detector");
    check(execution.result.inputSequence == 42);

    connector.shutdown();
    check(connector.status().state == algorithm_connector::AlgorithmState::Stopped);
}

void testInvalidInputIsRejected()
{
    FakeConnector connector;
    check(connector.initialize());

    algorithm_connector::AlgorithmInput input;
    const auto execution = connector.process(input);

    check(!execution.result.succeeded);
    check(execution.result.algorithmId == "fake.detector");
    check(execution.result.message == "Invalid input");
}

} // namespace

int main()
{
    testDescriptorAndCapabilities();
    testInputAndResultContract();
    testInvalidInputIsRejected();
    return 0;
}
