#pragma once

#include "AlgorithmManagement/FramePreparationTypes.h"

#include <optional>

namespace algorithm_management
{

struct MappedRectangle
{
    RectD baseFrameRectangle;
    bool fullyWithinImageContent = false;
};

class CoordinateMapping final
{
public:
    CoordinateMapping() = default;
    CoordinateMapping(RectI sourceRoi, double scaleX, double scaleY,
                      int contentWidth, int contentHeight,
                      int padLeft, int padTop, int padRight, int padBottom);

    std::optional<PointD> toBaseFrame(PointD preparedPoint) const noexcept;
    MappedRectangle toBaseFrame(RectD preparedRectangle) const noexcept;

    const RectI& sourceRoi() const noexcept { return sourceRoi_; }
    double scaleX() const noexcept { return scaleX_; }
    double scaleY() const noexcept { return scaleY_; }
    int contentWidth() const noexcept { return contentWidth_; }
    int contentHeight() const noexcept { return contentHeight_; }
    int padLeft() const noexcept { return padLeft_; }
    int padTop() const noexcept { return padTop_; }
    int padRight() const noexcept { return padRight_; }
    int padBottom() const noexcept { return padBottom_; }

private:
    RectI sourceRoi_{};
    double scaleX_ = 1.0;
    double scaleY_ = 1.0;
    int contentWidth_ = 0;
    int contentHeight_ = 0;
    int padLeft_ = 0;
    int padTop_ = 0;
    int padRight_ = 0;
    int padBottom_ = 0;
};

} // namespace algorithm_management
