#include "AlgorithmConnector/AlgorithmDispatcher.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <utility>

namespace
{
using namespace std::chrono_literals;

class ReplacementConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    explicit ReplacementConnector(std::string id) : id_(std::move(id))
    {
        descriptor_.id = id_;
        descriptor_.displayName = id_;
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }

    bool initialize() override { initialized.store(true); return true; }

    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input) override
    {
        algorithm_connector::AlgorithmExecution execution;
        execution.result.algorithmId = id_;
        execution.result.inputSequence = input.frame->sequence;
        execution.result.succeeded = true;
        processed.fetch_add(1);
        return execution;
    }

    void shutdown() noexcept override { stopped.store(true); }
    algorithm_connector::AlgorithmStatus status() const noexcept override { return {}; }

    std::atomic<bool> initialized{false};
    std::atomic<bool> stopped{false};
    std::atomic<int> processed{0};

private:
    std::string id_;
    algorithm_connector::AlgorithmDescriptor descriptor_;
};

std::shared_ptr<const rod::contracts::s02s03::FrameV1> makeFrame()
{
    auto frame = std::make_shared<rod::contracts::s02s03::FrameV1>();
    frame->image = cv::Mat(2, 2, CV_8UC3, cv::Scalar(0, 0, 0));
    frame->pixelFormat = rod::contracts::s02s03::PixelFormatV1::BGR8;
    frame->colorSpace = rod::contracts::s02s03::ColorSpaceV1::BGR;
    frame->sessionId = "ReplacementTest";
    frame->sequence = 1;
    return frame;
}

bool waitFor(const std::atomic<int>& value)
{
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (value.load() == 1) return true;
        std::this_thread::sleep_for(2ms);
    }
    return value.load() == 1;
}
}

int main()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto first = std::make_shared<ReplacementConnector>("template-matching");
    auto second = std::make_shared<ReplacementConnector>("template-matching");

    if (!dispatcher.addConnector(first) || !dispatcher.start()) return 1;
    if (dispatcher.removeConnector("template-matching")) return 2;
    dispatcher.stop();
    if (!first->stopped.load()) return 3;
    if (!dispatcher.removeConnector("template-matching")) return 4;

    if (!dispatcher.addConnector(second) || !dispatcher.start()) return 5;
    if (dispatcher.submit(makeFrame()) != 1 || !waitFor(second->processed)) return 6;
    dispatcher.stop();

    if (!second->initialized.load() || !second->stopped.load()) return 7;
    return 0;
}
