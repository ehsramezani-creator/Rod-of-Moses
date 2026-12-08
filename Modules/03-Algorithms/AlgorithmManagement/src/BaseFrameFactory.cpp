#include "AlgorithmManagement/BaseFrameFactory.h"

#include <cstring>
#include <limits>
#include <new>
#include <vector>

namespace algorithm_management
{

BaseFrameCreationResult BaseFrameFactory::create(
    const framecore::StandardFrame& frame,
    const framecore::SourceDescriptor& sourceDescriptor,
    std::uint64_t generation,
    BaseFrameCreationLimits limits)
{
    if (!frame.isValid())
        return {{}, BaseFrameCreationErrorCode::InvalidStandardFrame,
                "StandardFrame must contain a non-empty CV_8UC3 BGR image and source name."};

    const int width = frame.image.cols;
    const int height = frame.image.rows;
    if (width <= 0 || height <= 0 ||
        static_cast<std::size_t>(width) >
            std::numeric_limits<std::size_t>::max() / 3U)
    {
        return {{}, BaseFrameCreationErrorCode::InvalidDimensions,
                "StandardFrame dimensions are invalid."};
    }
    const std::size_t stride = static_cast<std::size_t>(width) * 3U;

    if (stride > static_cast<std::size_t>(std::numeric_limits<int>::max())
        || static_cast<std::size_t>(height) >
            std::numeric_limits<std::size_t>::max() / stride)
    {
        return {{}, BaseFrameCreationErrorCode::InvalidDimensions,
                "StandardFrame dimensions or packed storage size are invalid."};
    }

    const auto inputHeight = static_cast<std::size_t>(height);
    const auto byteCount = stride * inputHeight;
    if (limits.maxDimension <= 0 || limits.maxBytes == 0 ||
        width > limits.maxDimension || height > limits.maxDimension ||
        byteCount > limits.maxBytes)
    {
        return {{}, BaseFrameCreationErrorCode::ResourceLimitExceeded,
                "StandardFrame exceeds configured BaseFrame resource limits."};
    }

    try
    {
        auto pixels = std::make_shared<std::vector<std::uint8_t>>(
            byteCount);

        for (int row = 0; row < height; ++row)
        {
            std::memcpy(pixels->data() + static_cast<std::size_t>(row) * stride,
                        frame.image.ptr(row), stride);
        }

        std::shared_ptr<const std::vector<std::uint8_t>> immutablePixels = pixels;
        auto base = std::shared_ptr<const BaseFrame>(new BaseFrame(
            std::move(immutablePixels), width, height, static_cast<int>(stride),
            generation, frame.sequence, frame.capturedAt, frame.standardizedAt,
            frame.sourceName, sourceDescriptor));

        return {std::move(base), BaseFrameCreationErrorCode::None, {}};
    }
    catch (const std::bad_alloc&)
    {
        return {{}, BaseFrameCreationErrorCode::AllocationFailure,
                "Unable to allocate immutable BaseFrame pixel storage."};
    }
}

} // namespace algorithm_management
