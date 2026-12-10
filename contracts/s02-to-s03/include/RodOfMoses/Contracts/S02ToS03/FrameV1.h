#pragma once

#include <opencv2/core/mat.hpp>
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

enum class PixelFormatV1 : std::uint8_t { BGR8, RGB8, GRAY8, BGRA8, HSV8 };
enum class ColorSpaceV1 : std::uint8_t { BGR, RGB, Gray, HSV };
enum class MediaClockDomainV1 : std::uint8_t { Unknown, SourcePresentationTime, SourceDecodeTime };
struct MediaTimestampV1 { std::int64_t nanoseconds = 0; MediaClockDomainV1 clockDomain = MediaClockDomainV1::Unknown; };

enum class CoordinateSpaceV1 : std::uint8_t { AlgorithmOutputPixels, NormalizedFramePixels, StandardFramePixels, SourceClientPixels, WindowPixels, DesktopPixels };
enum class CoordinateTransformOperationV1 : std::uint8_t { Identity, Stretch, Crop, Preserve };
struct CoordinateRectangleV1 { double x=0.0, y=0.0, width=0.0, height=0.0; bool operator==(const CoordinateRectangleV1&) const = default; };

// Geometry only: no S01 source descriptor or S02 implementation types cross this boundary.
struct CoordinateTransformV1 final {
    std::uint32_t version = 1;
    CoordinateSpaceV1 fromSpace = CoordinateSpaceV1::NormalizedFramePixels;
    CoordinateSpaceV1 toSpace = CoordinateSpaceV1::StandardFramePixels;
    int inputWidth=0, inputHeight=0, outputWidth=0, outputHeight=0;
    std::array<double,6> matrix{1.0,0.0,0.0,0.0,1.0,0.0};
    CoordinateRectangleV1 validInputRegion{};
    CoordinateTransformOperationV1 operation = CoordinateTransformOperationV1::Identity;
    bool isValid() const noexcept {
        if(version!=1 || inputWidth<=0 || inputHeight<=0 || outputWidth<=0 || outputHeight<=0) return false;
        for(double v:matrix) if(!std::isfinite(v)) return false;
        const double det=matrix[0]*matrix[4]-matrix[1]*matrix[3];
        const auto&r=validInputRegion;
        return std::isfinite(det)&&det!=0.0&&std::isfinite(r.x)&&std::isfinite(r.y)&&
            std::isfinite(r.width)&&std::isfinite(r.height)&&r.x>=0&&r.y>=0&&
            r.width>0&&r.height>0&&r.x+r.width<=inputWidth&&r.y+r.height<=inputHeight;
    }
};

struct FrameV1 final {
    std::uint32_t contractVersion = FrameContractVersionV1;
    cv::Mat image;
    PixelFormatV1 pixelFormat = PixelFormatV1::BGR8;
    ColorSpaceV1 colorSpace = ColorSpaceV1::BGR;
    std::chrono::steady_clock::time_point capturedAt{};
    std::chrono::steady_clock::time_point normalizedAt{};
    std::optional<MediaTimestampV1> mediaTimestamp;
    std::string sessionId; // Opaque identity; deliberately carries no source kind/name.
    std::uint64_t sequence = 0;
    std::optional<CoordinateTransformV1> coordinateTransform;

    FrameV1() = default;
    FrameV1(const FrameV1& other) : contractVersion(other.contractVersion), image(other.image.clone()),
        pixelFormat(other.pixelFormat), colorSpace(other.colorSpace), capturedAt(other.capturedAt),
        normalizedAt(other.normalizedAt), mediaTimestamp(other.mediaTimestamp), sessionId(other.sessionId),
        sequence(other.sequence), coordinateTransform(other.coordinateTransform) {}
    FrameV1& operator=(const FrameV1& other) {
        if(this!=&other) { cv::Mat copy=other.image.clone(); contractVersion=other.contractVersion;
            image=std::move(copy); pixelFormat=other.pixelFormat; colorSpace=other.colorSpace;
            capturedAt=other.capturedAt; normalizedAt=other.normalizedAt; mediaTimestamp=other.mediaTimestamp;
            sessionId=other.sessionId; sequence=other.sequence; coordinateTransform=other.coordinateTransform; }
        return *this;
    }
    FrameV1(FrameV1&&) noexcept = default;
    FrameV1& operator=(FrameV1&&) noexcept = default;
    bool isValid() const noexcept {
        if(contractVersion!=FrameContractVersionV1 || image.empty() || sessionId.empty()) return false;
        const bool pair=(pixelFormat==PixelFormatV1::BGR8&&colorSpace==ColorSpaceV1::BGR)||
            (pixelFormat==PixelFormatV1::RGB8&&colorSpace==ColorSpaceV1::RGB)||
            (pixelFormat==PixelFormatV1::GRAY8&&colorSpace==ColorSpaceV1::Gray)||
            (pixelFormat==PixelFormatV1::BGRA8&&colorSpace==ColorSpaceV1::BGR)||
            (pixelFormat==PixelFormatV1::HSV8&&colorSpace==ColorSpaceV1::HSV);
        if(!pair) return false;
        const int expected=(pixelFormat==PixelFormatV1::GRAY8)?CV_8UC1:
            (pixelFormat==PixelFormatV1::BGRA8)?CV_8UC4:CV_8UC3;
        return image.type()==expected && (!coordinateTransform ||
            (coordinateTransform->isValid() && coordinateTransform->inputWidth==image.cols &&
             coordinateTransform->inputHeight==image.rows));
    }
};
} // namespace rod::contracts::s02s03
