#include "RodOfMoses/Contracts/S02ToS03/FrameV1.h"

#include <opencv2/core.hpp>

#include <cstdlib>

using namespace rod::contracts::s02s03;

int main()
{
    FrameV1 frame;
    frame.image = cv::Mat(3, 4, CV_8UC3, cv::Scalar(1, 2, 3));
    frame.sessionId = "opaque-session";
    frame.sequence = 17;
    if (!frame.isValid())
        return EXIT_FAILURE;

    FrameV1 copy = frame;
    if (copy.image.data == frame.image.data)
        return EXIT_FAILURE;
    frame.image.at<cv::Vec3b>(0, 0)[0] = 99;
    if (copy.image.at<cv::Vec3b>(0, 0)[0] != 1)
        return EXIT_FAILURE;

    copy.contractVersion = FrameContractVersionV1 + 1;
    if (copy.isValid())
        return EXIT_FAILURE;

    CoordinateTransformV1 transform;
    transform.inputWidth = 4;
    transform.inputHeight = 3;
    transform.outputWidth = 4;
    transform.outputHeight = 3;
    transform.validInputRegion = {0.0, 0.0, 4.0, 3.0};
    if (!transform.isValid())
        return EXIT_FAILURE;

    transform.matrix[0] = 0.0;
    transform.matrix[4] = 0.0;
    if (transform.isValid())
        return EXIT_FAILURE;

    transform.matrix = {1.0, 0.0, 10.0, 0.0, 1.0, 0.0};
    if (transform.isValid())
        return EXIT_FAILURE;

    transform.matrix = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    transform.fromSpace = static_cast<CoordinateSpaceV1>(255);
    if (transform.isValid())
        return EXIT_FAILURE;

    transform.fromSpace = CoordinateSpaceV1::NormalizedFramePixels;
    transform.operation = static_cast<CoordinateTransformOperationV1>(255);
    if (transform.isValid())
        return EXIT_FAILURE;

    return EXIT_SUCCESS;
}
