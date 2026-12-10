#pragma once

#include <opencv2/core/mat.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace rod::contracts::s02s03
{

inline constexpr std::uint32_t FrameContractVersionV1 = 1;

enum class PixelFormatV1 : std::uint8_t
{
    BGR8, RGB8, GRAY8, BGRA8, HSV8
};

enum class ColorSpaceV1 : std::uint8_t
{
    BGR, RGB, Gray, HSV
};

enum class MediaClockDomainV1 : std::uint8_t
{
    Unknown, MediaTimeline
};

struct MediaTimestampV1 final
{
    std::int64_t nanoseconds = 0;
    MediaClockDomainV1 clockDomain = MediaClockDomainV1::Unknown;
};

enum class CoordinateSpaceV1 : std::uint8_t
{
    AlgorithmOutputPixels,
    NormalizedFramePixels,
    StandardFramePixels,
    SourceClientPixels,
    WindowPixels,
    DesktopPixels
};

enum class CoordinateTransformOperationV1 : std::uint8_t
{
    Identity, Stretch, Crop, Preserve
};

struct CoordinateRectangleV1 final
{
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;

    bool operator==(const CoordinateRectangleV1&) const = default;
};

// Geometry only: no S01 source descriptor or S02 implementation types cross
// this boundary. Matrix coordinates use a top-left origin and pixel-edge
// positions, matching the Adaptor coordinate contract.
struct CoordinateTransformV1 final
{
    std::uint32_t version = 1;
    CoordinateSpaceV1 fromSpace = CoordinateSpaceV1::NormalizedFramePixels;
    CoordinateSpaceV1 toSpace = CoordinateSpaceV1::StandardFramePixels;
    int inputWidth = 0;
    int inputHeight = 0;
    int outputWidth = 0;
    int outputHeight = 0;

    // Row-major affine matrix:
    // x' = matrix[0] * x + matrix[1] * y + matrix[2]
    // y' = matrix[3] * x + matrix[4] * y + matrix[5]
    std::array<double, 6> matrix{1.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    CoordinateRectangleV1 validInputRegion{};
    CoordinateTransformOperationV1 operation =
        CoordinateTransformOperationV1::Identity;

    [[nodiscard]] bool isValid() const noexcept
    {
        if (version != 1 ||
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
            region.x < 0.0 || region.y < 0.0 ||
            region.width <= 0.0 || region.height <= 0.0)
            return false;

        const double right = region.x + region.width;
        const double bottom = region.y + region.height;
        if (!std::isfinite(right) || !std::isfinite(bottom) ||
            right > static_cast<double>(inputWidth) ||
            bottom > static_cast<double>(inputHeight))
            return false;

        const double outputTolerance = 1.0e-9 * std::max(
            {1.0, static_cast<double>(outputWidth),
             static_cast<double>(outputHeight)});
        const CoordinateRectangleV1 corners[] = {
            {region.x, region.y, 0.0, 0.0},
            {right, region.y, 0.0, 0.0},
            {right, bottom, 0.0, 0.0},
            {region.x, bottom, 0.0, 0.0}
        };
        for (const auto& corner : corners)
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

private:
    static bool isSupported(CoordinateSpaceV1 value) noexcept
    {
        switch (value)
        {
        case CoordinateSpaceV1::AlgorithmOutputPixels:
        case CoordinateSpaceV1::NormalizedFramePixels:
        case CoordinateSpaceV1::StandardFramePixels:
        case CoordinateSpaceV1::SourceClientPixels:
        case CoordinateSpaceV1::WindowPixels:
        case CoordinateSpaceV1::DesktopPixels:
            return true;
        }
        return false;
    }

    static bool isSupported(CoordinateTransformOperationV1 value) noexcept
    {
        switch (value)
        {
        case CoordinateTransformOperationV1::Identity:
        case CoordinateTransformOperationV1::Stretch:
        case CoordinateTransformOperationV1::Crop:
        case CoordinateTransformOperationV1::Preserve:
            return true;
        }
        return false;
    }
};

struct FrameV1 final
{
    std::uint32_t contractVersion = FrameContractVersionV1;
    cv::Mat image;
    PixelFormatV1 pixelFormat = PixelFormatV1::BGR8;
    ColorSpaceV1 colorSpace = ColorSpaceV1::BGR;
    std::chrono::steady_clock::time_point capturedAt{};
    std::chrono::steady_clock::time_point normalizedAt{};
    std::optional<MediaTimestampV1> mediaTimestamp;
    std::string sessionId; // Opaque identity; no source kind or source name.
    std::uint64_t sequence = 0;
    std::optional<CoordinateTransformV1> coordinateTransform;

    FrameV1() = default;

    FrameV1(const FrameV1& other)
        : contractVersion(other.contractVersion),
          image(other.image.clone()),
          pixelFormat(other.pixelFormat),
          colorSpace(other.colorSpace),
          capturedAt(other.capturedAt),
          normalizedAt(other.normalizedAt),
          mediaTimestamp(other.mediaTimestamp),
          sessionId(other.sessionId),
          sequence(other.sequence),
          coordinateTransform(other.coordinateTransform)
    {
    }

    FrameV1& operator=(const FrameV1& other)
    {
        if (this != &other)
        {
            cv::Mat independentImage = other.image.clone();
            contractVersion = other.contractVersion;
            image = std::move(independentImage);
            pixelFormat = other.pixelFormat;
            colorSpace = other.colorSpace;
            capturedAt = other.capturedAt;
            normalizedAt = other.normalizedAt;
            mediaTimestamp = other.mediaTimestamp;
            sessionId = other.sessionId;
            sequence = other.sequence;
            coordinateTransform = other.coordinateTransform;
        }
        return *this;
    }

    FrameV1(FrameV1&&) noexcept = default;
    FrameV1& operator=(FrameV1&&) noexcept = default;

    [[nodiscard]] bool isValid() const noexcept
    {
        if (contractVersion != FrameContractVersionV1 ||
            image.empty() || sessionId.empty())
            return false;

        const bool validFormatColorPair =
            (pixelFormat == PixelFormatV1::BGR8 && colorSpace == ColorSpaceV1::BGR) ||
            (pixelFormat == PixelFormatV1::RGB8 && colorSpace == ColorSpaceV1::RGB) ||
            (pixelFormat == PixelFormatV1::GRAY8 && colorSpace == ColorSpaceV1::Gray) ||
            (pixelFormat == PixelFormatV1::BGRA8 && colorSpace == ColorSpaceV1::BGR) ||
            (pixelFormat == PixelFormatV1::HSV8 && colorSpace == ColorSpaceV1::HSV);
        if (!validFormatColorPair)
            return false;

        const int expectedType = pixelFormat == PixelFormatV1::GRAY8
            ? CV_8UC1
            : pixelFormat == PixelFormatV1::BGRA8 ? CV_8UC4 : CV_8UC3;

        return image.type() == expectedType &&
            (!coordinateTransform ||
             (coordinateTransform->isValid() &&
              coordinateTransform->inputWidth == image.cols &&
              coordinateTransform->inputHeight == image.rows));
    }
};

} // namespace rod::contracts::s02s03
