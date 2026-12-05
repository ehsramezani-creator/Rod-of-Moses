#pragma once

#include "Adaptor/FrameCoordinateTransform.h"
#include "Adaptor/ProcessingProfile.h"
#include "FrameSource.h"

#include <opencv2/core/mat.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace adaptor
{

// Output of FrameNormalizer. Unlike FrameCore::StandardFrame, this contract
// supports multiple explicit pixel layouts and color spaces.
struct NormalizedFrame final
{
    cv::Mat image;
    PixelFormat pixelFormat = PixelFormat::BGR8;
    ColorSpace colorSpace = ColorSpace::BGR;
    // Optional media timeline; capturedAt/normalizedAt remain steady_clock.
    std::optional<framecore::MediaTimestamp> mediaTimestamp;
    std::optional<framecore::SourceGeometryV1> sourceGeometry;
    std::chrono::steady_clock::time_point capturedAt{};
    std::chrono::steady_clock::time_point normalizedAt{};
    std::string sourceName;
    framecore::SourceDescriptor sourceDescriptor;
    std::uint64_t sequence = 0;
    // Versioned normalized-pixel -> standardized-source-pixel transform.
    // Source-client/window/desktop stages are absent until the capture source
    // can provide exact per-frame geometry.
    std::optional<CoordinateTransformV1> coordinateTransform;

    NormalizedFrame() = default;

    NormalizedFrame(const NormalizedFrame& other)
        : image(other.image.clone()),
          pixelFormat(other.pixelFormat),
          colorSpace(other.colorSpace),
          mediaTimestamp(other.mediaTimestamp),
          sourceGeometry(other.sourceGeometry),
          capturedAt(other.capturedAt),
          normalizedAt(other.normalizedAt),
          sourceName(other.sourceName),
          sourceDescriptor(other.sourceDescriptor),
          sequence(other.sequence),
          coordinateTransform(other.coordinateTransform)
    {
    }

    NormalizedFrame& operator=(const NormalizedFrame& other)
    {
        if (this != &other)
        {
            cv::Mat independentImage = other.image.clone();
            image = std::move(independentImage);
            pixelFormat = other.pixelFormat;
            colorSpace = other.colorSpace;
            mediaTimestamp = other.mediaTimestamp;
            sourceGeometry = other.sourceGeometry;
            capturedAt = other.capturedAt;
            normalizedAt = other.normalizedAt;
            sourceName = other.sourceName;
            sourceDescriptor = other.sourceDescriptor;
            sequence = other.sequence;
            coordinateTransform = other.coordinateTransform;
        }
        return *this;
    }

    NormalizedFrame(NormalizedFrame&&) noexcept = default;
    NormalizedFrame& operator=(NormalizedFrame&&) noexcept = default;

    bool isValid() const noexcept
    {
        if (image.empty() || sourceName.empty())
            return false;

        const bool rectifiedGeometry = sourceGeometry &&
            sourceGeometry->space == framecore::SourceGeometrySpace::RectifiedFramePixels;
        if (rectifiedGeometry != projectiveTransform.has_value())
            return false;

        if (coordinateTransform)
        {
            const auto& transform = *coordinateTransform;
            if (!transform.isValid() ||
                transform.fromSpace != CoordinateSpace::NormalizedFramePixels ||
                transform.toSpace != CoordinateSpace::StandardFramePixels ||
                transform.inputWidth != image.cols ||
                transform.inputHeight != image.rows ||
                transform.sourceName != sourceName ||
                transform.sourceId != sourceDescriptor.sourceId ||
                transform.frameSequence != sequence ||
                transform.sourceGeneration != sourceDescriptor.sourceGeneration ||
                transform.sourceSessionId != sourceDescriptor.sourceSessionId)
                return false;

            if (sourceGeometry)
            {
                if (!sourceGeometry->isValidFor(
                        static_cast<std::uint32_t>(transform.outputWidth),
                        static_cast<std::uint32_t>(transform.outputHeight)) ||
                    transform.sourceGeometryRevision != sourceGeometry->revision)
                    return false;
            }
            else if (transform.sourceGeometryRevision)
            {
                return false;
            }
        }

        const bool validFormatColorPair =
            (pixelFormat == PixelFormat::BGR8 && colorSpace == ColorSpace::BGR) ||
            (pixelFormat == PixelFormat::RGB8 && colorSpace == ColorSpace::RGB) ||
            (pixelFormat == PixelFormat::GRAY8 && colorSpace == ColorSpace::Gray) ||
            (pixelFormat == PixelFormat::BGRA8 && colorSpace == ColorSpace::BGR) ||
            (pixelFormat == PixelFormat::HSV8 && colorSpace == ColorSpace::HSV);

        if (!validFormatColorPair)
            return false;

        switch (pixelFormat)
        {
        case PixelFormat::BGR8:
        case PixelFormat::RGB8:
        case PixelFormat::HSV8:
            return image.type() == CV_8UC3;
        case PixelFormat::GRAY8:
            return image.type() == CV_8UC1;
        case PixelFormat::BGRA8:
            return image.type() == CV_8UC4;
        }

        return false;
    }
};

} // namespace adaptor
