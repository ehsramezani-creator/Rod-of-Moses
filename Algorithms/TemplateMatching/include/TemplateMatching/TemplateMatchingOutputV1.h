#pragma once

#include "AlgorithmConnector/IAlgorithmOutput.h"

#include <opencv2/core/types.hpp>

#include <cstdint>

namespace templatematching
{

enum class TemplateMatchState
{
    Matched,
    NoMatch
};

// Versioned, immutable-by-contract payload in normalized-frame coordinates.
class TemplateMatchingOutputV1 final : public algorithm_connector::IAlgorithmOutput
{
public:
    TemplateMatchingOutputV1(TemplateMatchState matchState, double rawScore,
                             int matchingMethod, cv::Rect matchRectangle)
        : state(matchState), score(rawScore), method(matchingMethod),
          rectangle(matchRectangle) {}

    std::string_view typeId() const noexcept override
    {
        return "opencv.template-matching";
    }

    std::uint32_t schemaVersion() const noexcept override { return 1; }

    const TemplateMatchState state;
    const double score;
    const int method;
    const cv::Rect rectangle;
};

} // namespace templatematching
