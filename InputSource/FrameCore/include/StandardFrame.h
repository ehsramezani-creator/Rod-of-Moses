#pragma once

#include "FrameSource.h"

#include <opencv2/core/mat.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace framecore
{

// Standardized frame contract:
// - CV_8UC3 image in BGR order
// - configured dimensions
// - capture and standardization timestamps
// - source identity and sequence number
//
// Copying a StandardFrame creates an independent pixel buffer.
// Moving a StandardFrame transfers its image storage.
struct StandardFrame
{
    cv::Mat image;
    std::optional<MediaTimestamp> mediaTimestamp;
    std::optional<SourceGeometryV1> geometry;
    // Both timestamps below remain in the monotonic steady_clock domain.
    std::chrono::steady_clock::time_point capturedAt{};
    std::chrono::steady_clock::time_point standardizedAt{};
    std::string sourceName;
    std::uint64_t sequence = 0;
    // Optional source-position frame number for presentation/metadata; sequence remains the processing order.
    std::uint64_t displayFrameNumber = 0;

    StandardFrame() = default;

    StandardFrame(const StandardFrame& other)
        : image(other.image.clone()),
          mediaTimestamp(other.mediaTimestamp),
          geometry(other.geometry),
          capturedAt(other.capturedAt),
          standardizedAt(other.standardizedAt),
          sourceName(other.sourceName),
          sequence(other.sequence),
          displayFrameNumber(other.displayFrameNumber)
    {
    }

    StandardFrame& operator=(const StandardFrame& other)
    {
        if (this != &other)
        {
            cv::Mat independentImage = other.image.clone();

            image = std::move(independentImage);
            mediaTimestamp = other.mediaTimestamp;
            geometry = other.geometry;
            capturedAt = other.capturedAt;
            standardizedAt = other.standardizedAt;
            sourceName = other.sourceName;
            sequence = other.sequence;
            displayFrameNumber = other.displayFrameNumber;
        }

        return *this;
    }

    StandardFrame(StandardFrame&&) noexcept = default;
    StandardFrame& operator=(StandardFrame&&) noexcept = default;

    bool isValid() const noexcept
    {
        return !image.empty()
            && image.type() == CV_8UC3
            && !sourceName.empty()
            && (!geometry || geometry->isValidFor(
                static_cast<std::uint32_t>(image.cols),
                static_cast<std::uint32_t>(image.rows)));
    }
};

} // namespace framecore
