#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace adaptor
{

// Coordinates use a top-left origin, +X right, +Y down, and pixel-edge
// positions. Rectangles are half-open: [x, x + width) x [y, y + height).
// OpenCV integer pixel-index coordinates address pixel centers; convert them
// to this convention by adding 0.5 to each coordinate.
enum class CoordinateSpace : std::uint8_t
{
    AlgorithmOutputPixels,
    NormalizedFramePixels,
    StandardFramePixels,
    SourceClientPixels,
    CameraSensorPixels,
    RectifiedFramePixels,
    WindowPixels,
    DesktopPixels
};

enum class CoordinateTransformOperation : std::uint8_t
{
    Identity,
    Stretch,
    Crop,
    Preserve
};

enum class CoordinateMappingStatus : std::uint8_t
{
    Valid,
    PartiallyClipped,
    OutsideContent,
    PaddedRegion,
    Unavailable,
    InvalidInput,
    InvalidTransform
};

struct CoordinatePoint final
{
    double x = 0.0;
    double y = 0.0;
};

struct CoordinateRectangle final
{
    bool operator==(const CoordinateRectangle&) const = default;

    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

struct CoordinatePointMapping final
{
    CoordinateMappingStatus status = CoordinateMappingStatus::Unavailable;
    CoordinatePoint point{};
    bool hasValue = false;
};

struct CoordinateRectangleMapping final
{
    CoordinateMappingStatus status = CoordinateMappingStatus::Unavailable;
    CoordinateRectangle rectangle{};
    bool hasValue = false;
};

// One immutable-by-contract, versioned affine stage. The initial Adaptor
// implementation records NormalizedFramePixels -> StandardFramePixels.
// Source generation/session and source-geometry revisions remain optional:
// they must not be fabricated when the upstream source contract cannot supply
// them.
struct CoordinateTransformV1 final
{
    static constexpr std::uint32_t CurrentVersion = 1;

    std::uint32_t version = CurrentVersion;
    CoordinateSpace fromSpace = CoordinateSpace::NormalizedFramePixels;
    CoordinateSpace toSpace = CoordinateSpace::StandardFramePixels;
    int inputWidth = 0;
    int inputHeight = 0;
    int outputWidth = 0;
    int outputHeight = 0;

    // Row-major affine matrix:
    // x' = matrix[0] * x + matrix[1] * y + matrix[2]
    // y' = matrix[3] * x + matrix[4] * y + matrix[5]
    std::array<double, 6> matrix{1.0, 0.0, 0.0, 0.0, 1.0, 0.0};

    // Valid (non-padding / non-cropped) region in fromSpace, half-open.
    CoordinateRectangle validInputRegion{};

    CoordinateTransformOperation operation = CoordinateTransformOperation::Identity;

    // Immutable frame provenance available at the Adaptor boundary.
    std::string sourceName;
    std::string sourceId;
    std::uint64_t frameSequence = 0;
    std::optional<std::uint64_t> sourceGeneration;
    std::string sourceSessionId;
    std::optional<std::uint64_t> sourceGeometryRevision;

    bool operator==(const CoordinateTransformV1&) const = default;

    bool isValid() const noexcept
    {
        if (version != CurrentVersion ||
            inputWidth <= 0 || inputHeight <= 0 ||
            outputWidth <= 0 || outputHeight <= 0 ||
            !isSupported(fromSpace) || !isSupported(toSpace) ||
            !isSupported(operation))
            return false;

        for (const double value : matrix)
        {
            if (!std::isfinite(value))
                return false;
        }

        const double determinant =
            matrix[0] * matrix[4] - matrix[1] * matrix[3];
        if (!std::isfinite(determinant) || determinant == 0.0)
            return false;

        const auto& region = validInputRegion;
        if (!std::isfinite(region.x) || !std::isfinite(region.y) ||
            !std::isfinite(region.width) || !std::isfinite(region.height) ||
            region.width <= 0.0 || region.height <= 0.0)
            return false;

        const double right = region.x + region.width;
        const double bottom = region.y + region.height;
        if (!std::isfinite(right) || !std::isfinite(bottom) ||
            region.x < 0.0 || region.y < 0.0 ||
            right > static_cast<double>(inputWidth) ||
            bottom > static_cast<double>(inputHeight))
            return false;

        const double outputTolerance = 1.0e-9 * std::max(
            {1.0, static_cast<double>(outputWidth),
             static_cast<double>(outputHeight)});
        const CoordinatePoint validCorners[] = {
            {region.x, region.y}, {right, region.y},
            {right, bottom}, {region.x, bottom}
        };
        for (const auto& corner : validCorners)
        {
            const double mappedX = matrix[0] * corner.x +
                matrix[1] * corner.y + matrix[2];
            const double mappedY = matrix[3] * corner.x +
                matrix[4] * corner.y + matrix[5];
            if (!std::isfinite(mappedX) || !std::isfinite(mappedY) ||
                mappedX < -outputTolerance || mappedY < -outputTolerance ||
                mappedX > static_cast<double>(outputWidth) + outputTolerance ||
                mappedY > static_cast<double>(outputHeight) + outputTolerance)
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

        const double x = matrix[0] * point.x + matrix[1] * point.y + matrix[2];
        const double y = matrix[3] * point.x + matrix[4] * point.y + matrix[5];
        if (!std::isfinite(x) || !std::isfinite(y))
            return {CoordinateMappingStatus::InvalidTransform, {}, false};

        const bool insideFrame = point.x >= 0.0 && point.y >= 0.0 &&
            point.x < static_cast<double>(inputWidth) &&
            point.y < static_cast<double>(inputHeight);
        if (!insideFrame)
            return {CoordinateMappingStatus::OutsideContent, {x, y}, true};

        const auto& region = validInputRegion;
        const bool insideContent = point.x >= region.x && point.y >= region.y &&
            point.x < region.x + region.width &&
            point.y < region.y + region.height;
        if (insideContent)
            return {CoordinateMappingStatus::Valid, {x, y}, true};

        return {
            operation == CoordinateTransformOperation::Preserve
                ? CoordinateMappingStatus::PaddedRegion
                : CoordinateMappingStatus::OutsideContent,
            {x, y},
            true
        };
    }

    CoordinateRectangleMapping mapRectangle(
        CoordinateRectangle rectangle) const noexcept
    {
        if (!isValid())
            return {CoordinateMappingStatus::InvalidTransform, {}, false};

        if (!std::isfinite(rectangle.x) || !std::isfinite(rectangle.y) ||
            !std::isfinite(rectangle.width) || !std::isfinite(rectangle.height) ||
            rectangle.width <= 0.0 || rectangle.height <= 0.0)
            return {CoordinateMappingStatus::InvalidInput, {}, false};

        const double right = rectangle.x + rectangle.width;
        const double bottom = rectangle.y + rectangle.height;
        if (!std::isfinite(right) || !std::isfinite(bottom))
            return {CoordinateMappingStatus::InvalidInput, {}, false};

        const CoordinatePoint corners[] = {
            {rectangle.x, rectangle.y}, {right, rectangle.y},
            {right, bottom}, {rectangle.x, bottom}
        };

        double minX = 0.0;
        double minY = 0.0;
        double maxX = 0.0;
        double maxY = 0.0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const double x = matrix[0] * corners[i].x +
                matrix[1] * corners[i].y + matrix[2];
            const double y = matrix[3] * corners[i].x +
                matrix[4] * corners[i].y + matrix[5];
            if (!std::isfinite(x) || !std::isfinite(y))
                return {CoordinateMappingStatus::InvalidTransform, {}, false};

            if (i == 0)
            {
                minX = maxX = x;
                minY = maxY = y;
            }
            else
            {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
        }

        const double mappedWidth = maxX - minX;
        const double mappedHeight = maxY - minY;
        if (!std::isfinite(mappedWidth) || !std::isfinite(mappedHeight))
            return {CoordinateMappingStatus::InvalidTransform, {}, false};

        const bool overlapsFrame =
            right > 0.0 && bottom > 0.0 &&
            rectangle.x < static_cast<double>(inputWidth) &&
            rectangle.y < static_cast<double>(inputHeight);
        if (!overlapsFrame)
        {
            return {CoordinateMappingStatus::OutsideContent,
                    {minX, minY, mappedWidth, mappedHeight}, true};
        }

        const auto& region = validInputRegion;
        const double contentRight = region.x + region.width;
        const double contentBottom = region.y + region.height;
        const bool overlapsContent =
            right > region.x && bottom > region.y &&
            rectangle.x < contentRight && rectangle.y < contentBottom;
        if (!overlapsContent)
        {
            const auto status = operation == CoordinateTransformOperation::Preserve
                ? CoordinateMappingStatus::PaddedRegion
                : CoordinateMappingStatus::OutsideContent;
            return {status, {minX, minY, mappedWidth, mappedHeight}, true};
        }

        const bool fullyInsideContent =
            rectangle.x >= region.x && rectangle.y >= region.y &&
            right <= contentRight && bottom <= contentBottom &&
            rectangle.x >= 0.0 && rectangle.y >= 0.0 &&
            right <= static_cast<double>(inputWidth) &&
            bottom <= static_cast<double>(inputHeight);

        return {
            fullyInsideContent ? CoordinateMappingStatus::Valid
                               : CoordinateMappingStatus::PartiallyClipped,
            {minX, minY, mappedWidth, mappedHeight},
            true
        };
    }

    // The current valid-input metadata is rectangular, so inverse mapping is
    // exposed for axis-aligned stages only. Rotated/sheared stages need polygon
    // validity metadata before an inverse can classify content safely.
    std::optional<CoordinateTransformV1> inverse() const
    {
        if (!isValid() || matrix[1] != 0.0 || matrix[3] != 0.0)
            return std::nullopt;

        const double determinant =
            matrix[0] * matrix[4] - matrix[1] * matrix[3];
        const double inverseDeterminant = 1.0 / determinant;

        CoordinateTransformV1 result = *this;
        result.fromSpace = toSpace;
        result.toSpace = fromSpace;
        result.inputWidth = outputWidth;
        result.inputHeight = outputHeight;
        result.outputWidth = inputWidth;
        result.outputHeight = inputHeight;
        result.matrix = {
            matrix[4] * inverseDeterminant,
            -matrix[1] * inverseDeterminant,
            (matrix[1] * matrix[5] - matrix[4] * matrix[2]) * inverseDeterminant,
            -matrix[3] * inverseDeterminant,
            matrix[0] * inverseDeterminant,
            (matrix[3] * matrix[2] - matrix[0] * matrix[5]) * inverseDeterminant
        };

        const auto& region = validInputRegion;
        const CoordinatePoint corners[] = {
            {region.x, region.y},
            {region.x + region.width, region.y},
            {region.x + region.width, region.y + region.height},
            {region.x, region.y + region.height}
        };

        double minX = 0.0;
        double minY = 0.0;
        double maxX = 0.0;
        double maxY = 0.0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const double x = matrix[0] * corners[i].x +
                matrix[1] * corners[i].y + matrix[2];
            const double y = matrix[3] * corners[i].x +
                matrix[4] * corners[i].y + matrix[5];
            if (!std::isfinite(x) || !std::isfinite(y))
                return std::nullopt;

            if (i == 0)
            {
                minX = maxX = x;
                minY = maxY = y;
            }
            else
            {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
        }

        result.validInputRegion = {minX, minY, maxX - minX, maxY - minY};
        if (!result.isValid())
            return std::nullopt;
        return result;
    }

private:
    static bool isSupported(CoordinateSpace value) noexcept
    {
        switch (value)
        {
        case CoordinateSpace::AlgorithmOutputPixels:
        case CoordinateSpace::NormalizedFramePixels:
        case CoordinateSpace::StandardFramePixels:
        case CoordinateSpace::SourceClientPixels:
        case CoordinateSpace::CameraSensorPixels:
        case CoordinateSpace::RectifiedFramePixels:
        case CoordinateSpace::WindowPixels:
        case CoordinateSpace::DesktopPixels:
            return true;
        }
        return false;
    }

    static bool isSupported(CoordinateTransformOperation value) noexcept
    {
        switch (value)
        {
        case CoordinateTransformOperation::Identity:
        case CoordinateTransformOperation::Stretch:
        case CoordinateTransformOperation::Crop:
        case CoordinateTransformOperation::Preserve:
            return true;
        }
        return false;
    }
};

} // namespace adaptor
