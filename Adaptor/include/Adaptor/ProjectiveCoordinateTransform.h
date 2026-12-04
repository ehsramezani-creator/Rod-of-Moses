#pragma once

#include "Adaptor/FrameCoordinateTransform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace adaptor
{

// A projective stage maps a convex quadrilateral in one coordinate space to
// another. Unlike CoordinateTransformV1, it does not approximate the mapped
// quadrilateral with an axis-aligned rectangle.
struct CoordinateQuadrilateral final
{
    std::array<CoordinatePoint, 4> points{};
};

struct CoordinateQuadrilateralMapping final
{
    CoordinateMappingStatus status = CoordinateMappingStatus::Unavailable;
    CoordinateQuadrilateral quadrilateral{};
    bool hasValue = false;
};

enum class CoordinateTransformProvenance : std::uint8_t
{
    Derived,
    NativeCapture,
    UserCalibrated
};

// Version 2 is deliberately separate from CoordinateTransformV1. V1 remains
// the affine normalization contract; V2 represents a projective homography,
// including perspective caused by an oblique camera view of a planar surface.
//
// Coordinates use the shared top-left, +X-right, +Y-down, pixel-edge convention.
// Bounds may have negative origins (for example, a virtual desktop spanning
// monitors to the left of the primary display).
struct CoordinateTransformV2 final
{
    static constexpr std::uint32_t CurrentVersion = 2;

    std::uint32_t version = CurrentVersion;
    CoordinateSpace fromSpace = CoordinateSpace::StandardFramePixels;
    CoordinateSpace toSpace = CoordinateSpace::DesktopPixels;
    CoordinateRectangle inputBounds{};
    CoordinateRectangle outputBounds{};

    // Row-major homography:
    // x' = (m[0]x + m[1]y + m[2]) / (m[6]x + m[7]y + m[8])
    // y' = (m[3]x + m[4]y + m[5]) / (m[6]x + m[7]y + m[8])
    std::array<double, 9> matrix{1.0, 0.0, 0.0,
                                 0.0, 1.0, 0.0,
                                 0.0, 0.0, 1.0};

    // The calibrated/authoritative domain is a convex quadrilateral in
    // fromSpace. Points outside it are not validly projectable, even if the
    // homography happens to return finite numbers there.
    CoordinateQuadrilateral validInputRegion{};

    std::string sourceId;
    std::string sourceSessionId;
    std::uint64_t sourceGeneration = 0;
    std::uint64_t frameSequence = 0;
    std::optional<std::uint64_t> sourceGeometryRevision;
    std::string calibrationId;
    std::optional<std::uint64_t> calibrationRevision;
    CoordinateTransformProvenance provenance =
        CoordinateTransformProvenance::Derived;


    bool isValid() const noexcept
    {
        if (version != CurrentVersion ||
            !isSupported(fromSpace) || !isSupported(toSpace) ||
            fromSpace == toSpace ||
            !validBounds(inputBounds) || !validBounds(outputBounds))
            return false;

        if (provenance == CoordinateTransformProvenance::UserCalibrated &&
            (calibrationId.empty() || !calibrationRevision ||
             *calibrationRevision == 0))
            return false;

        for (const double value : matrix)
        {
            if (!std::isfinite(value))
                return false;
        }
        if (!hasStableDeterminant(matrix))
            return false;

        double matrixScale = 0.0;
        for (const double value : matrix)
            matrixScale = std::max(matrixScale, std::abs(value));
        if (!std::isfinite(matrixScale) || matrixScale == 0.0)
            return false;

        std::array<double, 9> normalized{};
        for (std::size_t index = 0; index < matrix.size(); ++index)
            normalized[index] = matrix[index] / matrixScale;

        if (!isConvex(validInputRegion))
            return false;

        double denominatorSign = 0.0;
        for (const auto& point : validInputRegion.points)
        {
            if (!inside(point, inputBounds))
                return false;

            const double denominator =
                normalized[6] * point.x + normalized[7] * point.y + normalized[8];
            const double denominatorScale = std::max(
                {1.0, std::abs(normalized[6] * point.x),
                 std::abs(normalized[7] * point.y), std::abs(normalized[8])});
            if (!std::isfinite(denominator) ||
                std::abs(denominator) <= 1.0e-12 * denominatorScale)
                return false;

            const double sign = denominator > 0.0 ? 1.0 : -1.0;
            if (denominatorSign != 0.0 && sign != denominatorSign)
                return false;
            denominatorSign = sign;

            CoordinatePoint mapped;
            if (!mapUnchecked(point, mapped) || !insideWithTolerance(mapped, outputBounds))
                return false;
        }
        return true;
    }

    CoordinatePointMapping mapPoint(CoordinatePoint point) const noexcept
    {
        if (!isValid())
            return {CoordinateMappingStatus::InvalidTransform, {}, false};
        if (!std::isfinite(point.x) || !std::isfinite(point.y))
            return {CoordinateMappingStatus::InvalidInput, {}, false};

        CoordinatePoint mapped;
        if (!mapUnchecked(point, mapped))
            return {CoordinateMappingStatus::InvalidTransform, {}, false};

        if (!inside(point, inputBounds) || !inside(point, validInputRegion) ||
            !insideWithTolerance(mapped, outputBounds))
            return {CoordinateMappingStatus::OutsideContent, mapped, true};

        return {CoordinateMappingStatus::Valid, mapped, true};
    }

    CoordinateQuadrilateralMapping mapRectangle(
        CoordinateRectangle rectangle) const noexcept
    {
        if (!isValid())
            return {CoordinateMappingStatus::InvalidTransform, {}, false};
        if (!validBounds(rectangle))
            return {CoordinateMappingStatus::InvalidInput, {}, false};

        const double right = rectangle.x + rectangle.width;
        const double bottom = rectangle.y + rectangle.height;
        const CoordinatePoint corners[] = {
            {rectangle.x, rectangle.y}, {right, rectangle.y},
            {right, bottom}, {rectangle.x, bottom}
        };

        CoordinateQuadrilateralMapping result;
        bool allValid = true;
        bool anyValid = false;
        for (std::size_t i = 0; i < 4; ++i)
        {
            if (!mapUnchecked(corners[i], result.quadrilateral.points[i]))
                return {CoordinateMappingStatus::InvalidTransform, {}, false};

            const bool valid = inside(corners[i], inputBounds) &&
                inside(corners[i], validInputRegion) &&
                insideWithTolerance(result.quadrilateral.points[i], outputBounds);
            allValid = allValid && valid;
            anyValid = anyValid || valid;
        }

        result.status = allValid ? CoordinateMappingStatus::Valid
            : anyValid ? CoordinateMappingStatus::PartiallyClipped
                       : CoordinateMappingStatus::OutsideContent;
        result.hasValue = true;
        return result;
    }

    std::optional<CoordinateTransformV2> inverse() const
    {
        if (!isValid())
            return std::nullopt;

        double scale = 0.0;
        for (const double value : matrix)
            scale = std::max(scale, std::abs(value));
        if (!std::isfinite(scale) || scale == 0.0)
            return std::nullopt;

        const double a = matrix[0] / scale, b = matrix[1] / scale;
        const double c = matrix[2] / scale, d = matrix[3] / scale;
        const double e = matrix[4] / scale, f = matrix[5] / scale;
        const double g = matrix[6] / scale, h = matrix[7] / scale;
        const double i = matrix[8] / scale;
        const double determinant =
            a * (e * i - f * h) - b * (d * i - f * g) +
            c * (d * h - e * g);
        if (!std::isfinite(determinant) || determinant == 0.0 ||
            !hasStableDeterminant(matrix))
            return std::nullopt;

        const double inv = 1.0 / determinant;
        CoordinateTransformV2 result = *this;
        result.fromSpace = toSpace;
        result.toSpace = fromSpace;
        result.inputBounds = outputBounds;
        result.outputBounds = inputBounds;
        result.matrix = {
            (e * i - f * h) * inv, (c * h - b * i) * inv,
            (b * f - c * e) * inv,
            (f * g - d * i) * inv, (a * i - c * g) * inv,
            (c * d - a * f) * inv,
            (d * h - e * g) * inv, (b * g - a * h) * inv,
            (a * e - b * d) * inv
        };

        for (std::size_t index = 0; index < 4; ++index)
        {
            if (!mapUnchecked(validInputRegion.points[index],
                              result.validInputRegion.points[index]))
                return std::nullopt;
        }
        if (!result.isValid())
            return std::nullopt;
        return result;
    }

private:
    // Compare the determinant with the product of row norms rather than the
    // cube of the largest coefficient. The latter incorrectly rejects valid
    // inverse homographies when a pixel-space translation dominates otherwise
    // small inverse coefficients.
    static bool hasStableDeterminant(
        const std::array<double, 9>& values) noexcept
    {
        double scale = 0.0;
        for (const double value : values)
        {
            if (!std::isfinite(value))
                return false;
            scale = std::max(scale, std::abs(value));
        }
        if (scale == 0.0)
            return false;

        std::array<double, 9> normalized{};
        for (std::size_t index = 0; index < values.size(); ++index)
            normalized[index] = values[index] / scale;

        const double row0 = std::hypot(
            std::hypot(normalized[0], normalized[1]), normalized[2]);
        const double row1 = std::hypot(
            std::hypot(normalized[3], normalized[4]), normalized[5]);
        const double row2 = std::hypot(
            std::hypot(normalized[6], normalized[7]), normalized[8]);
        const double rowNormProduct = row0 * row1 * row2;
        if (!std::isfinite(rowNormProduct) || rowNormProduct == 0.0)
            return false;

        const double determinant =
            normalized[0] * (normalized[4] * normalized[8] -
                             normalized[5] * normalized[7]) -
            normalized[1] * (normalized[3] * normalized[8] -
                             normalized[5] * normalized[6]) +
            normalized[2] * (normalized[3] * normalized[7] -
                             normalized[4] * normalized[6]);
        return std::isfinite(determinant) &&
            std::abs(determinant) > 1.0e-12 * rowNormProduct;
    }

    static bool validBounds(const CoordinateRectangle& bounds) noexcept
    {
        return std::isfinite(bounds.x) && std::isfinite(bounds.y) &&
            std::isfinite(bounds.width) && std::isfinite(bounds.height) &&
            bounds.width > 0.0 && bounds.height > 0.0 &&
            std::isfinite(bounds.x + bounds.width) &&
            std::isfinite(bounds.y + bounds.height);
    }

    static bool inside(CoordinatePoint point,
                       const CoordinateRectangle& bounds) noexcept
    {
        return point.x >= bounds.x && point.y >= bounds.y &&
            point.x <= bounds.x + bounds.width &&
            point.y <= bounds.y + bounds.height;
    }

    // Projective arithmetic can place an exact boundary point a few ULPs
    // outside its destination bounds (notably at negative virtual-desktop
    // origins). Keep input-domain classification exact, but tolerate a
    // scale-relative rounding margin when validating mapped output edges.
    static bool insideWithTolerance(
        CoordinatePoint point, const CoordinateRectangle& bounds) noexcept
    {
        const double right = bounds.x + bounds.width;
        const double bottom = bounds.y + bounds.height;
        const double tolerance = 1.0e-9 * std::max(
            {1.0, std::abs(bounds.x), std::abs(bounds.y),
             std::abs(right), std::abs(bottom), bounds.width, bounds.height});
        return point.x >= bounds.x - tolerance &&
            point.y >= bounds.y - tolerance &&
            point.x <= right + tolerance &&
            point.y <= bottom + tolerance;
    }

    static bool inside(CoordinatePoint point,
                       const CoordinateQuadrilateral& polygon) noexcept
    {
        double sign = 0.0;
        for (std::size_t index = 0; index < 4; ++index)
        {
            const auto& a = polygon.points[index];
            const auto& b = polygon.points[(index + 1) % 4];
            const double cross =
                (b.x - a.x) * (point.y - a.y) -
                (b.y - a.y) * (point.x - a.x);
            if (std::abs(cross) <= 1.0e-10)
                continue;
            const double current = cross > 0.0 ? 1.0 : -1.0;
            if (sign != 0.0 && current != sign)
                return false;
            sign = current;
        }
        return true;
    }

    static bool isConvex(const CoordinateQuadrilateral& polygon) noexcept
    {
        double sign = 0.0;
        double twiceArea = 0.0;
        for (std::size_t index = 0; index < 4; ++index)
        {
            const auto& a = polygon.points[index];
            const auto& b = polygon.points[(index + 1) % 4];
            const auto& c = polygon.points[(index + 2) % 4];
            if (!std::isfinite(a.x) || !std::isfinite(a.y))
                return false;
            const double cross =
                (b.x - a.x) * (c.y - b.y) -
                (b.y - a.y) * (c.x - b.x);
            if (!std::isfinite(cross) || std::abs(cross) <= 1.0e-10)
                return false;
            const double current = cross > 0.0 ? 1.0 : -1.0;
            if (sign != 0.0 && current != sign)
                return false;
            sign = current;
            twiceArea += a.x * b.y - b.x * a.y;
        }
        return std::isfinite(twiceArea) && std::abs(twiceArea) > 1.0e-10;
    }

    bool mapUnchecked(CoordinatePoint point,
                      CoordinatePoint& mapped) const noexcept
    {
        double scale = 0.0;
        for (const double value : matrix)
            scale = std::max(scale, std::abs(value));
        if (!std::isfinite(scale) || scale == 0.0)
            return false;

        const double m0 = matrix[0] / scale, m1 = matrix[1] / scale;
        const double m2 = matrix[2] / scale, m3 = matrix[3] / scale;
        const double m4 = matrix[4] / scale, m5 = matrix[5] / scale;
        const double m6 = matrix[6] / scale, m7 = matrix[7] / scale;
        const double m8 = matrix[8] / scale;
        const double denominator = m6 * point.x + m7 * point.y + m8;
        const double denominatorScale = std::max(
            {1.0, std::abs(m6 * point.x), std::abs(m7 * point.y), std::abs(m8)});
        if (!std::isfinite(denominator) ||
            std::abs(denominator) <= 1.0e-12 * denominatorScale)
            return false;

        mapped.x = (m0 * point.x + m1 * point.y + m2) / denominator;
        mapped.y = (m3 * point.x + m4 * point.y + m5) / denominator;
        return std::isfinite(mapped.x) && std::isfinite(mapped.y);
    }

    static bool isSupported(CoordinateSpace value) noexcept
    {
        switch (value)
        {
        case CoordinateSpace::AlgorithmOutputPixels:
        case CoordinateSpace::NormalizedFramePixels:
        case CoordinateSpace::StandardFramePixels:
        case CoordinateSpace::SourceClientPixels:
        case CoordinateSpace::WindowPixels:
        case CoordinateSpace::DesktopPixels:
            return true;
        }
        return false;
    }
};

} // namespace adaptor
