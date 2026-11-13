#pragma once

#include <opencv2/imgproc.hpp>

namespace templatematching
{

// Threshold is compared with the raw OpenCV score (not a normalized display score).
struct TemplateMatchingConfig final
{
    cv::Mat templateImage;
    int method = cv::TM_CCOEFF_NORMED;
    double acceptanceThreshold = 0.8;
};

} // namespace templatematching
