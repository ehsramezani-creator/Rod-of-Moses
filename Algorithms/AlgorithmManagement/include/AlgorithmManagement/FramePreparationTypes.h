#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace algorithm_management
{

enum class PixelFormat { BGR8, GRAY8 };
enum class ResizePolicy { Unspecified, Stretch, FitWithPadding };
enum class Interpolation { Unspecified, Nearest, Linear, Cubic, Area, Lanczos4 };

struct PointD { double x = 0.0; double y = 0.0; };
struct RectD { double x = 0.0; double y = 0.0; double width = 0.0; double height = 0.0; };

struct PointI
{
    int x = 0;
    int y = 0;
    friend bool operator==(const PointI&, const PointI&) = default;
};
struct SizeI
{
    int width = 0;
    int height = 0;
    friend bool operator==(const SizeI&, const SizeI&) = default;
};
struct RectI
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    friend bool operator==(const RectI&, const RectI&) = default;
};


struct FramePreparationMetrics
{
    std::size_t cachedEntries = 0;
    // Conservative output-byte reservations for retained cache entries;
    // this is not process RSS or a measurement of all live frame storage.
    std::size_t reservedOutputBytes = 0;
    std::uint64_t cacheHits = 0;
    std::uint64_t cacheMisses = 0;
    std::uint64_t uncachedRequests = 0;
};

enum class FramePreparationErrorCode
{
    None,
    InvalidBaseFrame,
    UnsupportedOutputFormat,
    InvalidRoi,
    InvalidTargetSize,
    ResizePolicyRequired,
    InvalidResizePolicy,
    InvalidInterpolation,
    ResourceLimitExceeded,
    AllocationFailure,
    ProcessingFailure
};

struct FramePreparationError
{
    FramePreparationErrorCode code = FramePreparationErrorCode::None;
    std::string message;
};

} // namespace algorithm_management
