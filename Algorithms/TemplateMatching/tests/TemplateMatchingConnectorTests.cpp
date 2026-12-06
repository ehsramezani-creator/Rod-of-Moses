#include "TemplateMatching/TemplateMatchingConnector.h"
#include "TemplateMatching/TemplateMatchingOutputV2.h"

#include <opencv2/core.hpp>

#include <cstdlib>
#include <iostream>
#include <memory>

namespace
{
void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}

cv::Mat makeTemplate()
{
    cv::Mat image(5, 5, CV_8UC3, cv::Scalar(0, 0, 0));
    for (int y = 0; y < image.rows; ++y)
        for (int x = 0; x < image.cols; ++x)
            image.at<cv::Vec3b>(y, x) = cv::Vec3b(
                static_cast<unsigned char>(x * 17 + y * 3),
                static_cast<unsigned char>(x * 5 + y * 19),
                static_cast<unsigned char>(x * 11 + y * 7));
    return image;
}

algorithm_connector::AlgorithmInput makeInput(const cv::Mat& image)
{
    auto frame = std::make_shared<adaptor::NormalizedFrame>();
    frame->image = image.clone();
    frame->sourceName = "synthetic-test";
    frame->sequence = 73;
    frame->pixelFormat = adaptor::PixelFormat::BGR8;
    frame->colorSpace = adaptor::ColorSpace::BGR;

    adaptor::CoordinateTransformV1 transform;
    transform.inputWidth = image.cols;
    transform.inputHeight = image.rows;
    transform.outputWidth = image.cols;
    transform.outputHeight = image.rows;
    transform.validInputRegion = {
        0.0, 0.0, static_cast<double>(image.cols), static_cast<double>(image.rows)};
    transform.sourceName = frame->sourceName;
    transform.frameSequence = frame->sequence;
    frame->coordinateTransform = transform;

    return {frame, {}, std::chrono::steady_clock::now(), 1};
}
}

int main()
{
    const cv::Mat templ = makeTemplate();
    cv::Mat source(24, 30, CV_8UC3, cv::Scalar(0, 0, 0));
    templ.copyTo(source(cv::Rect(9, 7, templ.cols, templ.rows)));

    templatematching::TemplateMatchingConfig config;
    config.templateImage = templ;
    config.method = cv::TM_SQDIFF_NORMED;
    config.acceptanceThreshold = 0.01;

    templatematching::TemplateMatchingConnector connector(config);
    check(connector.initialize(), "valid configuration initializes");
    const auto matched = connector.process(makeInput(source));
    check(matched.result.succeeded, "exact template execution succeeds");
    const auto output = std::dynamic_pointer_cast<
        const templatematching::TemplateMatchingOutputV2>(matched.output);
    check(static_cast<bool>(output), "typed V2 output is present");
    check(output->schemaVersion() == 2, "output reports schema version 2");
    check(output->state == templatematching::TemplateMatchState::Matched,
          "exact template is matched");
    check(output->rectangle == cv::Rect(9, 7, templ.cols, templ.rows),
          "match rectangle uses normalized-frame coordinates");
    check(output->coordinateSpace ==
              adaptor::CoordinateSpace::NormalizedFramePixels,
          "output declares its coordinate space explicitly");
    check(output->frameSequence == 73 && output->sourceGeneration == 1 &&
          output->coordinateTransform.has_value() &&
          output->coordinateTransform->frameSequence == 73 &&
          output->coordinateTransform->sourceGeneration == 1,
          "output preserves the originating frame sequence and transform provenance");
    check(output->score <= config.acceptanceThreshold, "raw score meets threshold");
    connector.shutdown();

    cv::Mat blank(24, 30, CV_8UC3, cv::Scalar(0, 0, 0));
    templatematching::TemplateMatchingConnector noMatch(config);
    check(noMatch.initialize(), "no-match configuration initializes");
    const auto missed = noMatch.process(makeInput(blank));
    const auto missedOutput = std::dynamic_pointer_cast<
        const templatematching::TemplateMatchingOutputV2>(missed.output);
    check(missed.result.succeeded, "NoMatch is a successful execution");
    check(missedOutput && missedOutput->state ==
          templatematching::TemplateMatchState::NoMatch, "threshold rejects blank frame");
    check(missedOutput->rectangle.empty(), "NoMatch has no detection rectangle");
    noMatch.shutdown();

    config.templateImage = cv::Mat(40, 40, CV_8UC3, cv::Scalar(1, 2, 3));
    templatematching::TemplateMatchingConnector invalid(config);
    check(invalid.initialize(), "valid template initializes independently of frame size");
    const auto invalidInput = invalid.process(makeInput(source));
    check(!invalidInput.result.succeeded, "template larger than frame is rejected");
    invalid.shutdown();

    config.method = 999;
    templatematching::TemplateMatchingConnector unsupported(config);
    check(!unsupported.initialize(), "unsupported OpenCV method is rejected");
    return 0;
}
