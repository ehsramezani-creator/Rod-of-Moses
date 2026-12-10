#include "Adaptor/S02ToS03FramePublisher.h"

#include <utility>

namespace adaptor
{

std::shared_ptr<const rod::contracts::s02s03::FrameV1>
S02ToS03FramePublisher::publish(
    const NormalizedFrame& source,
    std::string sessionId)
{
    namespace contract = rod::contracts::s02s03;

    if (!source.isValid() || sessionId.empty())
        return {};

    auto result = std::make_shared<contract::FrameV1>();
    result->image = source.image.clone();

    switch (source.pixelFormat)
    {
    case PixelFormat::BGR8: result->pixelFormat = contract::PixelFormatV1::BGR8; break;
    case PixelFormat::RGB8: result->pixelFormat = contract::PixelFormatV1::RGB8; break;
    case PixelFormat::GRAY8: result->pixelFormat = contract::PixelFormatV1::GRAY8; break;
    case PixelFormat::BGRA8: result->pixelFormat = contract::PixelFormatV1::BGRA8; break;
    case PixelFormat::HSV8: result->pixelFormat = contract::PixelFormatV1::HSV8; break;
    }

    switch (source.colorSpace)
    {
    case ColorSpace::BGR: result->colorSpace = contract::ColorSpaceV1::BGR; break;
    case ColorSpace::RGB: result->colorSpace = contract::ColorSpaceV1::RGB; break;
    case ColorSpace::Gray: result->colorSpace = contract::ColorSpaceV1::Gray; break;
    case ColorSpace::HSV: result->colorSpace = contract::ColorSpaceV1::HSV; break;
    }

    result->capturedAt = source.capturedAt;
    result->normalizedAt = source.normalizedAt;
    result->sessionId = std::move(sessionId);
    result->sequence = source.sequence;

    if (source.mediaTimestamp)
    {
        result->mediaTimestamp = contract::MediaTimestampV1{
            source.mediaTimestamp->value.count(),
            source.mediaTimestamp->clockDomain ==
                    framecore::MediaTimestampClockDomain::MediaTimeline
                ? contract::MediaClockDomainV1::MediaTimeline
                : contract::MediaClockDomainV1::Unknown};
    }

    if (source.coordinateTransform)
    {
        const auto& from = *source.coordinateTransform;
        contract::CoordinateTransformV1 to;
        to.version = from.version;
        to.inputWidth = from.inputWidth;
        to.inputHeight = from.inputHeight;
        to.outputWidth = from.outputWidth;
        to.outputHeight = from.outputHeight;
        to.matrix = from.matrix;
        to.validInputRegion = {
            from.validInputRegion.x,
            from.validInputRegion.y,
            from.validInputRegion.width,
            from.validInputRegion.height};
        to.operation = static_cast<contract::CoordinateTransformOperationV1>(
            from.operation);
        to.fromSpace = static_cast<contract::CoordinateSpaceV1>(from.fromSpace);
        to.toSpace = static_cast<contract::CoordinateSpaceV1>(from.toSpace);

        if (to.isValid())
            result->coordinateTransform = to;
    }

    return result->isValid()
        ? std::shared_ptr<const contract::FrameV1>(std::move(result))
        : nullptr;
}

} // namespace adaptor
