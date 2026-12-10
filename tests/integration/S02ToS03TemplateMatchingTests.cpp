#include "Adaptor/S02ToS03FramePublisher.h"
#include "AlgorithmManagement/AlgorithmManager.h"
#include "AlgorithmManagement/AlgorithmRegistry.h"
#include "TemplateMatching/TemplateMatchingModule.h"
#include "TemplateMatching/TemplateMatchingOutputV2.h"

#include <opencv2/core.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <thread>

using namespace std::chrono_literals;

int main()
{
    cv::Mat templ(5, 5, CV_8UC3);
    for (int y = 0; y < templ.rows; ++y)
        for (int x = 0; x < templ.cols; ++x)
            templ.at<cv::Vec3b>(y, x) = cv::Vec3b(
                static_cast<unsigned char>(x * 17 + y * 3),
                static_cast<unsigned char>(x * 5 + y * 19),
                static_cast<unsigned char>(x * 11 + y * 7));

    adaptor::NormalizedFrame normalized;
    normalized.image = cv::Mat(24, 30, CV_8UC3, cv::Scalar(0, 0, 0));
    templ.copyTo(normalized.image(cv::Rect(9, 7, templ.cols, templ.rows)));
    normalized.sourceName = "synthetic-s02-source";
    normalized.sequence = 42;
    normalized.pixelFormat = adaptor::PixelFormat::BGR8;
    normalized.colorSpace = adaptor::ColorSpace::BGR;
    normalized.capturedAt = std::chrono::steady_clock::now();
    normalized.normalizedAt = normalized.capturedAt;

    const auto frame = adaptor::S02ToS03FramePublisher::publish(normalized, "integration-session");
    if (!frame || !frame->isValid())
        return EXIT_FAILURE;

    auto registry = std::make_shared<algorithm_management::AlgorithmRegistry>();
    std::string error;
    if (!registry->registerModule(std::make_shared<templatematching::TemplateMatchingModule>(), error))
        return EXIT_FAILURE;

    algorithm_management::AlgorithmManager manager(registry);
    auto configuration = std::make_shared<const templatematching::TemplateMatchingConfiguration>(
        templ, cv::TM_SQDIFF_NORMED, 0.01);

    std::atomic<bool> completed{false};
    std::atomic<bool> succeeded{false};
    std::atomic<int> resultX{-1};
    std::atomic<int> resultY{-1};
    const bool enabled = manager.enable(
        templatematching::TemplateMatchingModuleId, configuration, {},
        [&](algorithm_management::AlgorithmManager::ImmutableExecution execution)
        {
            if (execution)
            {
                const auto output = std::dynamic_pointer_cast<
                    const templatematching::TemplateMatchingOutputV2>(execution->output);
                if (execution->result.succeeded && output &&
                    output->state == templatematching::TemplateMatchState::Matched)
                {
                    succeeded.store(true, std::memory_order_release);
                    resultX.store(output->rectangle.x, std::memory_order_release);
                    resultY.store(output->rectangle.y, std::memory_order_release);
                }
            }
            completed.store(true, std::memory_order_release);
        }, error);
    if (!enabled)
        return EXIT_FAILURE;

    if (manager.submit(frame) != 1)
        return EXIT_FAILURE;

    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (!completed.load(std::memory_order_acquire) &&
           std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(2ms);

    std::string disableError;
    manager.disable(templatematching::TemplateMatchingModuleId, disableError);
    return completed.load(std::memory_order_acquire) &&
           succeeded.load(std::memory_order_acquire) &&
           resultX.load(std::memory_order_acquire) == 9 &&
           resultY.load(std::memory_order_acquire) == 7
        ? EXIT_SUCCESS : EXIT_FAILURE;
}
