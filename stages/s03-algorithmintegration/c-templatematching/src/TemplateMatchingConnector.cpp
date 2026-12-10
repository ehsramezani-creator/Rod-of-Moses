#include "TemplateMatching/TemplateMatchingConnector.h"
#include "TemplateMatching/TemplateMatchingOutputV2.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <utility>

namespace templatematching
{

TemplateMatchingConnector::TemplateMatchingConnector(TemplateMatchingConfig config)
    : config_(std::move(config))
{
    descriptor_.id = "opencv.template-matching";
    descriptor_.displayName = "OpenCV Template Matching";
    descriptor_.version = "1.0";
    descriptor_.acceptedPixelFormats = {rod::contracts::s02s03::PixelFormatV1::BGR8};
    descriptor_.acceptedColorSpaces = {rod::contracts::s02s03::ColorSpaceV1::BGR};
}

const algorithm_connector::AlgorithmDescriptor&
TemplateMatchingConnector::descriptor() const noexcept
{
    return descriptor_;
}

bool TemplateMatchingConnector::isSupportedMethod(int method) noexcept
{
    return method >= cv::TM_SQDIFF && method <= cv::TM_CCOEFF_NORMED;
}

bool TemplateMatchingConnector::isLowerScoreBetter(int method) noexcept
{
    return method == cv::TM_SQDIFF || method == cv::TM_SQDIFF_NORMED;
}

bool TemplateMatchingConnector::initialize()
{
    if (config_.templateImage.empty() ||
        config_.templateImage.type() != CV_8UC3 ||
        !isSupportedMethod(config_.method) ||
        !std::isfinite(config_.acceptanceThreshold))
    {
        state_.store(algorithm_connector::AlgorithmState::Faulted,
                     std::memory_order_relaxed);
        return false;
    }

    templateImage_ = config_.templateImage.clone();
    state_.store(algorithm_connector::AlgorithmState::Ready,
                 std::memory_order_relaxed);
    return true;
}

algorithm_connector::AlgorithmExecution
TemplateMatchingConnector::failure(const char* message) const
{
    algorithm_connector::AlgorithmExecution execution;
    execution.result.algorithmId = descriptor_.id;
    execution.result.startedAt = std::chrono::steady_clock::now();
    execution.result.completedAt = std::chrono::steady_clock::now();
    execution.result.message = message;
    return execution;
}

algorithm_connector::AlgorithmExecution TemplateMatchingConnector::process(
    const algorithm_connector::AlgorithmInput& input)
{
    return process(input, algorithm_connector::AlgorithmExecutionContext{});
}

bool TemplateMatchingConnector::supportsCooperativeCancellation() const noexcept
{
    // OpenCV's monolithic matchTemplate call cannot be interrupted. The
    // managed worker path is therefore enabled only for the row/position
    // polled SQDIFF_NORMED implementation below.
    return config_.method == cv::TM_SQDIFF_NORMED;
}

algorithm_connector::AlgorithmExecution TemplateMatchingConnector::process(
    const algorithm_connector::AlgorithmInput& input,
    const algorithm_connector::AlgorithmExecutionContext& context)
{
    if (context.shouldStop())
        return failure("Template Matching execution cancelled");

    if (state_.load(std::memory_order_relaxed) !=
        algorithm_connector::AlgorithmState::Ready)
        return failure("Template Matching connector is not initialized");

    if (!input.isValid() || input.frame->pixelFormat != rod::contracts::s02s03::PixelFormatV1::BGR8 ||
        input.frame->colorSpace != rod::contracts::s02s03::ColorSpaceV1::BGR ||
        input.frame->image.type() != CV_8UC3)
        return failure("Template Matching requires a valid BGR8 normalized frame");

    if (templateImage_.cols > input.frame->image.cols ||
        templateImage_.rows > input.frame->image.rows)
        return failure("Template image is larger than the input frame");

    algorithm_connector::AlgorithmExecution execution;
    auto& result = execution.result;
    result.algorithmId = descriptor_.id;
    result.startedAt = std::chrono::steady_clock::now();

    try
    {
        double minimum = 0.0;
        double maximum = 0.0;
        cv::Point minimumLocation;
        cv::Point maximumLocation;

        if (config_.method == cv::TM_SQDIFF_NORMED)
        {
            // Cooperative normalized-SQDIFF implementation. Poll at every
            // candidate location so stop requests do not wait for a full
            // frame-wide OpenCV matchTemplate call.
            const double templateEnergy = cv::norm(templateImage_, cv::NORM_L2SQR);
            minimum = std::numeric_limits<double>::infinity();
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(10);
            for (int y = 0; y <= input.frame->image.rows - templateImage_.rows; ++y)
            {
                for (int x = 0; x <= input.frame->image.cols - templateImage_.cols; ++x)
                {
                    if (context.shouldStop() || std::chrono::steady_clock::now() >= deadline)
                    {
                        if (context.shouldStop())
                            return failure("Template Matching execution cancelled");
                    }
                    const cv::Mat candidate = input.frame->image(
                        cv::Rect(x, y, templateImage_.cols, templateImage_.rows));
                    const double candidateEnergy = cv::norm(candidate, cv::NORM_L2SQR);
                    const double denominator = std::sqrt(templateEnergy * candidateEnergy);
                    const double difference = cv::norm(candidate, templateImage_, cv::NORM_L2SQR);
                    const double scoreAtLocation = denominator > 0.0
                        ? difference / denominator : (difference == 0.0 ? 0.0 : 1.0);
                    if (scoreAtLocation < minimum)
                    {
                        minimum = scoreAtLocation;
                        minimumLocation = cv::Point(x, y);
                    }
                }
            }
            maximum = minimum;
            maximumLocation = minimumLocation;
        }
        else
        {
            cv::Mat scores;
            cv::matchTemplate(input.frame->image, templateImage_, scores, config_.method);
            if (context.shouldStop())
                return failure("Template Matching execution cancelled");
            cv::minMaxLoc(scores, &minimum, &maximum, &minimumLocation, &maximumLocation);
        }

        const bool lowerIsBetter = isLowerScoreBetter(config_.method);
        const double score = lowerIsBetter ? minimum : maximum;
        const cv::Point location = lowerIsBetter ? minimumLocation : maximumLocation;
        const bool matched = lowerIsBetter
            ? score <= config_.acceptanceThreshold
            : score >= config_.acceptanceThreshold;
        const cv::Rect rectangle = matched
            ? cv::Rect(location, templateImage_.size()) : cv::Rect{};

        auto frameTransform = input.frame->coordinateTransform;
        execution.output = std::make_shared<const TemplateMatchingOutputV2>(
            matched ? TemplateMatchState::Matched : TemplateMatchState::NoMatch,
            score, config_.method, rectangle, input.frame->sequence,
            input.generation, std::move(frameTransform));
        result.succeeded = true;
        result.message = matched ? "Template matched" : "No template match met the threshold";
    }
    catch (const cv::Exception& error)
    {
        result.message = error.what();
    }
    catch (const std::exception& error)
    {
        result.message = error.what();
    }

    result.completedAt = std::chrono::steady_clock::now();
    return execution;
}

void TemplateMatchingConnector::shutdown() noexcept
{
    templateImage_.release();
    state_.store(algorithm_connector::AlgorithmState::Stopped,
                 std::memory_order_relaxed);
}

algorithm_connector::AlgorithmStatus TemplateMatchingConnector::status() const noexcept
{
    const auto state = state_.load(std::memory_order_relaxed);
    return {state, state == algorithm_connector::AlgorithmState::Ready
        ? "Template Matching ready" : "Template Matching not ready"};
}

} // namespace templatematching
