#include "Adaptor/S02ToS03FramePublisher.h"

#include <opencv2/core.hpp>

#include <cstdlib>

int main()
{
    adaptor::NormalizedFrame source;
    source.image = cv::Mat(2, 3, CV_8UC3, cv::Scalar(10, 20, 30));
    source.sourceName = "LocalCamera";
    source.sequence = 23;
    source.pixelFormat = adaptor::PixelFormat::BGR8;
    source.colorSpace = adaptor::ColorSpace::BGR;
    source.capturedAt = std::chrono::steady_clock::time_point{} +
        std::chrono::milliseconds(100);
    source.normalizedAt = std::chrono::steady_clock::time_point{} +
        std::chrono::milliseconds(105);

    auto published = adaptor::S02ToS03FramePublisher::publish(
        source, "opaque-session-23");
    if (!published || !published->isValid())
        return EXIT_FAILURE;
    if (published->sessionId != "opaque-session-23" ||
        published->sequence != 23 ||
        published->pixelFormat != rod::contracts::s02s03::PixelFormatV1::BGR8 ||
        published->colorSpace != rod::contracts::s02s03::ColorSpaceV1::BGR)
        return EXIT_FAILURE;
    if (published->image.data == source.image.data)
        return EXIT_FAILURE;

    source.image.at<cv::Vec3b>(0, 0)[0] = 99;
    if (published->image.at<cv::Vec3b>(0, 0)[0] != 10)
        return EXIT_FAILURE;

    if (adaptor::S02ToS03FramePublisher::publish(source, {}).get() != nullptr)
        return EXIT_FAILURE;

    return EXIT_SUCCESS;
}
