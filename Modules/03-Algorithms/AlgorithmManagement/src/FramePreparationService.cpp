#include "AlgorithmManagement/FramePreparationService.h"

#include "AlgorithmManagement/BaseFrame.h"
#include "AlgorithmManagement/CoordinateMapping.h"
#include "AlgorithmManagement/IFramePreparationBatch.h"
#include "AlgorithmManagement/PreparedFrame.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <future>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <tuple>
#include <utility>
#include <vector>

namespace algorithm_management
{
namespace detail
{
namespace
{

struct RequestKey
{
    std::uint64_t generation = 0;
    std::uint64_t sequence = 0;
    RectI roi;
    PixelFormat format = PixelFormat::BGR8;
    bool hasTarget = false;
    SizeI target{};
    ResizePolicy policy = ResizePolicy::Unspecified;
    Interpolation interpolation = Interpolation::Unspecified;

    friend bool operator<(const RequestKey& a, const RequestKey& b) noexcept
    {
        return std::tie(a.generation, a.sequence,
                        a.roi.x, a.roi.y, a.roi.width, a.roi.height,
                        a.format, a.hasTarget, a.target.width, a.target.height,
                        a.policy, a.interpolation)
             < std::tie(b.generation, b.sequence,
                        b.roi.x, b.roi.y, b.roi.width, b.roi.height,
                        b.format, b.hasTarget, b.target.width, b.target.height,
                        b.policy, b.interpolation);
    }
};

FramePreparationResult failure(FramePreparationErrorCode code, const char* message)
{
    return {{}, {code, message}};
}

bool validFormat(PixelFormat format)
{
    return format == PixelFormat::BGR8 || format == PixelFormat::GRAY8;
}

bool validPolicy(ResizePolicy policy)
{
    return policy == ResizePolicy::Stretch || policy == ResizePolicy::FitWithPadding;
}

int cvInterpolation(Interpolation interpolation)
{
    switch (interpolation)
    {
    case Interpolation::Nearest: return cv::INTER_NEAREST;
    case Interpolation::Linear: return cv::INTER_LINEAR;
    case Interpolation::Cubic: return cv::INTER_CUBIC;
    case Interpolation::Area: return cv::INTER_AREA;
    case Interpolation::Lanczos4: return cv::INTER_LANCZOS4;
    default: return -1;
    }
}

} // namespace

class FramePreparationBatchImpl final : public IFramePreparationBatch
{
public:
    explicit FramePreparationBatchImpl(std::shared_ptr<const BaseFrame> baseFrame,
                                       FramePreparationLimits limits)
        : baseFrame_(std::move(baseFrame)), limits_(limits)
    {
    }

    FramePreparationResult prepare(const FramePreparationRequest& request) override
    {
        if (!baseFrame_ || !baseFrame_->data() || baseFrame_->width() <= 0
            || baseFrame_->height() <= 0 || baseFrame_->rowStrideBytes() <= 0
            || static_cast<std::int64_t>(baseFrame_->rowStrideBytes()) <
                static_cast<std::int64_t>(baseFrame_->width()) * 3)
            return failure(FramePreparationErrorCode::InvalidBaseFrame, "BaseFrame is invalid.");

        const auto inputWidth = static_cast<std::uint64_t>(baseFrame_->width());
        const auto inputHeight = static_cast<std::uint64_t>(baseFrame_->height());
        if (limits_.maxInputDimension <= 0 || limits_.maxInputPixels == 0 ||
            inputWidth > static_cast<std::uint64_t>(limits_.maxInputDimension) ||
            inputHeight > static_cast<std::uint64_t>(limits_.maxInputDimension) ||
            inputWidth > limits_.maxInputPixels / inputHeight)
            return failure(FramePreparationErrorCode::ResourceLimitExceeded,
                           "BaseFrame exceeds configured preparation input limits.");

        if (!validFormat(request.outputFormat))
            return failure(FramePreparationErrorCode::UnsupportedOutputFormat, "Requested output pixel format is unsupported.");

        if (request.targetSize &&
            (request.targetSize->width <= 0 || request.targetSize->height <= 0))
            return failure(FramePreparationErrorCode::InvalidTargetSize,
                           "Target dimensions must be positive.");

        const RectI roi = request.roi.value_or(RectI{0, 0, baseFrame_->width(), baseFrame_->height()});
        const std::int64_t roiRight = static_cast<std::int64_t>(roi.x) + roi.width;
        const std::int64_t roiBottom = static_cast<std::int64_t>(roi.y) + roi.height;
        if (roi.x < 0 || roi.y < 0 || roi.width <= 0 || roi.height <= 0
            || roiRight > baseFrame_->width() || roiBottom > baseFrame_->height())
            return failure(FramePreparationErrorCode::InvalidRoi, "ROI must be a non-empty rectangle fully inside BaseFrame.");

        const auto outputWidth = static_cast<std::uint64_t>(
            request.targetSize ? request.targetSize->width : roi.width);
        const auto outputHeight = static_cast<std::uint64_t>(
            request.targetSize ? request.targetSize->height : roi.height);
        const std::uint64_t channels =
            request.outputFormat == PixelFormat::BGR8 ? 3U : 1U;
        if (limits_.maxOutputDimension <= 0 || limits_.maxOutputPixels == 0 ||
            limits_.maxPreparedBytes == 0 ||
            outputWidth > static_cast<std::uint64_t>(limits_.maxOutputDimension) ||
            outputHeight > static_cast<std::uint64_t>(limits_.maxOutputDimension) ||
            outputWidth > limits_.maxOutputPixels / outputHeight ||
            outputWidth > static_cast<std::uint64_t>(
                std::numeric_limits<int>::max()) / channels ||
            outputWidth * channels > limits_.maxPreparedBytes / outputHeight)
            return failure(FramePreparationErrorCode::ResourceLimitExceeded,
                           "Requested output exceeds configured preparation resource limits.");

        const auto requestedBytes = static_cast<std::size_t>(
            outputWidth * channels * outputHeight);

        RequestKey key;
        key.generation = baseFrame_->generation();
        key.sequence = baseFrame_->sequence();
        key.roi = roi;
        key.format = request.outputFormat;
        key.hasTarget = request.targetSize.has_value();

        if (request.targetSize)
        {
            if (request.resizePolicy == ResizePolicy::Unspecified)
                return failure(FramePreparationErrorCode::ResizePolicyRequired, "A resize policy is required when target size is specified.");
            if (!validPolicy(request.resizePolicy))
                return failure(FramePreparationErrorCode::InvalidResizePolicy, "Resize policy is invalid.");
            if (cvInterpolation(request.interpolation) < 0)
                return failure(FramePreparationErrorCode::InvalidInterpolation, "A supported interpolation mode is required when resizing.");

            key.target = *request.targetSize;
            key.policy = request.resizePolicy;
            key.interpolation = request.interpolation;
        }

        std::shared_ptr<std::promise<FramePreparationResult>> producer;
        std::shared_future<FramePreparationResult> future;
        {
            std::lock_guard<std::mutex> lock(cacheMutex_);
            const auto found = cache_.find(key);
            if (found != cache_.end())
            {
                ++cacheHits_;
                future = found->second;
            }
            else
            {
                ++cacheMisses_;
                producer = std::make_shared<std::promise<FramePreparationResult>>();
                future = producer->get_future().share();
                // Once the per-batch cache reaches its ceiling, prepare this
                // request without retaining another future/result entry.
                if (cache_.size() < limits_.maxCacheEntries &&
                    cacheBytes_ <= limits_.maxCacheBytes &&
                    requestedBytes <= limits_.maxCacheBytes - cacheBytes_)
                {
                    cache_.emplace(key, future);
                    cacheBytes_ += requestedBytes;
                }
                else
                    ++uncachedRequests_;
            }
        }

        if (producer)
        {
            try { producer->set_value(transform(request, key)); }
            catch (const std::bad_alloc&)
            {
                producer->set_value(failure(FramePreparationErrorCode::AllocationFailure, "Frame preparation allocation failed."));
            }
            catch (const cv::Exception& error)
            {
                producer->set_value(failure(FramePreparationErrorCode::ProcessingFailure, error.what()));
            }
            catch (const std::exception& error)
            {
                producer->set_value(failure(FramePreparationErrorCode::ProcessingFailure, error.what()));
            }
            catch (...)
            {
                producer->set_value(failure(FramePreparationErrorCode::ProcessingFailure, "Unknown frame preparation failure."));
            }
        }

        return future.get();
    }

    FramePreparationMetrics metrics() const override
    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        return {
            cache_.size(),
            cacheBytes_,
            cacheHits_,
            cacheMisses_,
            uncachedRequests_
        };
    }

private:
    FramePreparationResult transform(const FramePreparationRequest& request, const RequestKey& key)
    {
        const int channels = request.outputFormat == PixelFormat::BGR8 ? 3 : 1;
        const int outputType = channels == 3 ? CV_8UC3 : CV_8UC1;
        const RectI roi = key.roi;

        cv::Mat base(baseFrame_->height(), baseFrame_->width(), CV_8UC3,
                     const_cast<std::uint8_t*>(baseFrame_->data()),
                     static_cast<std::size_t>(baseFrame_->rowStrideBytes()));
        cv::Mat cropped = base(cv::Rect(roi.x, roi.y, roi.width, roi.height));
        cv::Mat converted;
        if (request.outputFormat == PixelFormat::GRAY8)
            cv::cvtColor(cropped, converted, cv::COLOR_BGR2GRAY);
        else
            converted = cropped;

        cv::Mat output;
        int contentWidth = roi.width;
        int contentHeight = roi.height;
        int padLeft = 0, padTop = 0, padRight = 0, padBottom = 0;
        double scaleX = 1.0, scaleY = 1.0;

        if (!request.targetSize)
            output = converted.clone();
        else
        {
            const int targetWidth = request.targetSize->width;
            const int targetHeight = request.targetSize->height;
            if (request.resizePolicy == ResizePolicy::Stretch)
            {
                contentWidth = targetWidth;
                contentHeight = targetHeight;
            }
            else
            {
                const double scale = std::min(
                    static_cast<double>(targetWidth) / roi.width,
                    static_cast<double>(targetHeight) / roi.height);
                contentWidth = std::max(1, std::min(targetWidth,
                    static_cast<int>(std::lround(roi.width * scale))));
                contentHeight = std::max(1, std::min(targetHeight,
                    static_cast<int>(std::lround(roi.height * scale))));
                const int horizontal = targetWidth - contentWidth;
                const int vertical = targetHeight - contentHeight;
                padLeft = horizontal / 2;
                padRight = horizontal - padLeft;
                padTop = vertical / 2;
                padBottom = vertical - padTop;
            }

            cv::Mat resized;
            cv::resize(converted, resized, cv::Size(contentWidth, contentHeight),
                       0.0, 0.0, cvInterpolation(request.interpolation));
            scaleX = static_cast<double>(contentWidth) / roi.width;
            scaleY = static_cast<double>(contentHeight) / roi.height;

            if (request.resizePolicy == ResizePolicy::Stretch)
                output = std::move(resized);
            else
            {
                output = cv::Mat::zeros(targetHeight, targetWidth, outputType);
                resized.copyTo(output(cv::Rect(padLeft, padTop, contentWidth, contentHeight)));
            }
        }

        const std::size_t stride = static_cast<std::size_t>(output.cols) * output.elemSize();
        if (stride == 0 || stride > static_cast<std::size_t>(std::numeric_limits<int>::max())
            || static_cast<std::size_t>(output.rows) >
                std::numeric_limits<std::size_t>::max() / stride)
            return failure(FramePreparationErrorCode::InvalidTargetSize, "Prepared frame storage dimensions overflow.");

        auto pixels = std::make_shared<std::vector<std::uint8_t>>(
            stride * static_cast<std::size_t>(output.rows));
        for (int row = 0; row < output.rows; ++row)
            std::memcpy(pixels->data() + static_cast<std::size_t>(row) * stride,
                        output.ptr(row), stride);

        std::shared_ptr<const std::vector<std::uint8_t>> immutablePixels = pixels;
        CoordinateMapping mapping(
            roi, scaleX, scaleY, contentWidth, contentHeight,
            padLeft, padTop, padRight, padBottom);
        auto prepared = std::shared_ptr<const PreparedFrame>(new PreparedFrame(
            baseFrame_, std::move(immutablePixels), output.cols, output.rows,
            static_cast<int>(stride), request.outputFormat, std::move(mapping),
            std::chrono::steady_clock::now()));
        return {std::move(prepared), {}};
    }

    std::shared_ptr<const BaseFrame> baseFrame_;
    FramePreparationLimits limits_;
    mutable std::mutex cacheMutex_;
    std::map<RequestKey, std::shared_future<FramePreparationResult>> cache_;
    std::size_t cacheBytes_ = 0;
    std::uint64_t cacheHits_ = 0;
    std::uint64_t cacheMisses_ = 0;
    std::uint64_t uncachedRequests_ = 0;
};

} // namespace detail

std::shared_ptr<IFramePreparationBatch> FramePreparationService::beginBatch(
    std::shared_ptr<const BaseFrame> baseFrame) const
{
    return std::make_shared<detail::FramePreparationBatchImpl>(
        std::move(baseFrame), limits_);
}

} // namespace algorithm_management
