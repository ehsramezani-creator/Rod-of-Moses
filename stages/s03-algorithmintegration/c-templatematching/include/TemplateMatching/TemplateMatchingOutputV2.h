#pragma once

#include "TemplateMatching/TemplateMatchingOutputV1.h"
#include "RodOfMoses/Contracts/S02ToS03/FrameV1.h"

#include <optional>
#include <utility>

namespace templatematching
{

// Schema V2 explicitly identifies the rectangle's coordinate space and
// carries the immutable frame transform needed to map it to StandardFrame.
class TemplateMatchingOutputV2 final : public algorithm_connector::IAlgorithmOutput
{
public:
    TemplateMatchingOutputV2(
        TemplateMatchState matchState, double rawScore, int matchingMethod,
        cv::Rect matchRectangle, std::uint64_t sourceSequence,
        std::uint64_t sourceGeneration,
        std::optional<rod::contracts::s02s03::CoordinateTransformV1> frameTransform)
        : state(matchState), score(rawScore), method(matchingMethod),
          rectangle(matchRectangle), frameSequence(sourceSequence),
          sourceGeneration(sourceGeneration),
          coordinateTransform(std::move(frameTransform)) {}

    std::string_view typeId() const noexcept override
    {
        return "opencv.template-matching";
    }

    std::uint32_t schemaVersion() const noexcept override { return 2; }

    const TemplateMatchState state;
    const double score;
    const int method;
    const cv::Rect rectangle;
    const rod::contracts::s02s03::CoordinateSpaceV1 coordinateSpace =
        rod::contracts::s02s03::CoordinateSpaceV1::NormalizedFramePixels;
    const std::uint64_t frameSequence;
    const std::uint64_t sourceGeneration;
    const std::optional<rod::contracts::s02s03::CoordinateTransformV1> coordinateTransform;
};

} // namespace templatematching
