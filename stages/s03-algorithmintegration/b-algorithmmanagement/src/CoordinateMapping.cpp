#include "AlgorithmManagement/CoordinateMapping.h"

#include <algorithm>
#include <cmath>

namespace algorithm_management
{

CoordinateMapping::CoordinateMapping(
    RectI sourceRoi, double scaleX, double scaleY,
    int contentWidth, int contentHeight,
    int padLeft, int padTop, int padRight, int padBottom)
    : sourceRoi_(sourceRoi), scaleX_(scaleX), scaleY_(scaleY),
      contentWidth_(contentWidth), contentHeight_(contentHeight),
      padLeft_(padLeft), padTop_(padTop),
      padRight_(padRight), padBottom_(padBottom)
{
}

std::optional<PointD> CoordinateMapping::toBaseFrame(PointD point) const noexcept
{
    const double right = static_cast<double>(padLeft_ + contentWidth_);
    const double bottom = static_cast<double>(padTop_ + contentHeight_);
    if (point.x < padLeft_ || point.y < padTop_ || point.x >= right || point.y >= bottom
        || scaleX_ <= 0.0 || scaleY_ <= 0.0)
        return std::nullopt;

    return PointD{
        sourceRoi_.x + (point.x - padLeft_) / scaleX_,
        sourceRoi_.y + (point.y - padTop_) / scaleY_
    };
}

MappedRectangle CoordinateMapping::toBaseFrame(RectD rectangle) const noexcept
{
    const double left = rectangle.x;
    const double top = rectangle.y;
    const double right = rectangle.x + rectangle.width;
    const double bottom = rectangle.y + rectangle.height;

    const double contentRight = static_cast<double>(padLeft_ + contentWidth_);
    const double contentBottom = static_cast<double>(padTop_ + contentHeight_);
    const bool valid = rectangle.width >= 0.0 && rectangle.height >= 0.0
        && scaleX_ > 0.0 && scaleY_ > 0.0;
    const bool contained = valid && left >= padLeft_ && top >= padTop_
        && right <= contentRight && bottom <= contentBottom;

    const double x1 = sourceRoi_.x + (left - padLeft_) / scaleX_;
    const double y1 = sourceRoi_.y + (top - padTop_) / scaleY_;
    const double x2 = sourceRoi_.x + (right - padLeft_) / scaleX_;
    const double y2 = sourceRoi_.y + (bottom - padTop_) / scaleY_;

    return {
        {std::min(x1, x2), std::min(y1, y2),
         std::abs(x2 - x1), std::abs(y2 - y1)},
        contained
    };
}

} // namespace algorithm_management
