#include "Adaptor/ProfileValidator.h"

#include <cmath>
#include <algorithm>

namespace adaptor
{
namespace
{

bool isSupported(PixelFormat format) noexcept
{
    switch (format)
    {
    case PixelFormat::BGR8:
    case PixelFormat::RGB8:
    case PixelFormat::GRAY8:
    case PixelFormat::BGRA8:
    case PixelFormat::HSV8:
        return true;
    }

    return false;
}

bool isSupported(ColorSpace colorSpace) noexcept
{
    switch (colorSpace)
    {
    case ColorSpace::BGR:
    case ColorSpace::RGB:
    case ColorSpace::Gray:
    case ColorSpace::HSV:
        return true;
    }

    return false;
}

void appendPrefixed(
    std::vector<std::string>& destination,
    const std::vector<std::string>& source,
    const std::string& prefix)
{
    for (const std::string& error : source)
        destination.emplace_back(prefix + error);
}

} // namespace

ProfileValidationResult ProfileValidator::validate(
    const ProcessingProfile& profile,
    const AlgorithmInputSpec& algorithmSpec,
    const SourceFrameInfo& sourceInfo)
{
    ProfileValidationResult result;

    appendPrefixed(result.errors, profile.validate(), "Invalid processing profile: ");
    appendPrefixed(result.errors, algorithmSpec.validate(), "Invalid algorithm input specification: ");

    if (!sourceInfo.frameAvailable)
        result.errors.emplace_back("No source frame is available.");

    if (sourceInfo.width <= 0 || sourceInfo.height <= 0)
        result.errors.emplace_back("Source frame dimensions must be positive.");

    if (!std::isfinite(sourceInfo.nominalFps) || sourceInfo.nominalFps < 0.0)
        result.errors.emplace_back("Nominal source FPS capability must be finite and non-negative.");

    if (!isSupported(sourceInfo.pixelFormat))
        result.errors.emplace_back("Source pixel format is unsupported.");

    if (!isSupported(sourceInfo.colorSpace))
        result.errors.emplace_back("Source color space is unsupported.");

    if (!result.errors.empty())
        return result;

    // Zero in the profile means preserve the corresponding source property.
    const int outputWidth =
        profile.targetWidth() == 0 ? sourceInfo.width : profile.targetWidth();
    const int outputHeight =
        profile.targetHeight() == 0 ? sourceInfo.height : profile.targetHeight();
    // A requested delivery cap can reduce the source rate, but it cannot
    // increase source capability or prove that missing frames will exist.
    const double requestedDeliveryCap = profile.targetFps();
    const bool sourceFpsKnown = sourceInfo.nominalFps > 0.0;
    const double effectiveDeliveryFps = sourceFpsKnown
        ? (requestedDeliveryCap > 0.0
            ? std::min(sourceInfo.nominalFps, requestedDeliveryCap)
            : sourceInfo.nominalFps)
        : requestedDeliveryCap;

    if (algorithmSpec.minimumWidth() > 0 &&
        outputWidth < algorithmSpec.minimumWidth())
    {
        result.errors.emplace_back("Effective output width is below the algorithm minimum.");
    }

    if (algorithmSpec.minimumHeight() > 0 &&
        outputHeight < algorithmSpec.minimumHeight())
    {
        result.errors.emplace_back("Effective output height is below the algorithm minimum.");
    }

    if (algorithmSpec.maximumWidth() > 0 &&
        outputWidth > algorithmSpec.maximumWidth())
    {
        result.errors.emplace_back("Effective output width exceeds the algorithm maximum.");
    }

    if (algorithmSpec.maximumHeight() > 0 &&
        outputHeight > algorithmSpec.maximumHeight())
    {
        result.errors.emplace_back("Effective output height exceeds the algorithm maximum.");
    }

    const double outputAspectRatio =
        static_cast<double>(outputWidth) / static_cast<double>(outputHeight);

    if (algorithmSpec.minimumAspectRatio() > 0.0 &&
        outputAspectRatio < algorithmSpec.minimumAspectRatio())
    {
        result.errors.emplace_back("Effective output aspect ratio is below the algorithm minimum.");
    }

    if (algorithmSpec.maximumAspectRatio() > 0.0 &&
        outputAspectRatio > algorithmSpec.maximumAspectRatio())
    {
        result.errors.emplace_back("Effective output aspect ratio exceeds the algorithm maximum.");
    }

    const bool hasFpsConstraint =
        algorithmSpec.minimumFps() > 0.0 || algorithmSpec.maximumFps() > 0.0;

    if (hasFpsConstraint && effectiveDeliveryFps == 0.0)
    {
        result.errors.emplace_back(
            "Effective delivery FPS is unknown but the algorithm defines FPS constraints.");
    }
    else
    {
        if (algorithmSpec.minimumFps() > 0.0 && !sourceFpsKnown)
        {
            result.errors.emplace_back(
                "Nominal source FPS capability is unknown and cannot satisfy a minimum FPS requirement.");
        }
        else if (algorithmSpec.minimumFps() > 0.0
            && effectiveDeliveryFps < algorithmSpec.minimumFps())
        {
            result.errors.emplace_back(
                "Effective delivery FPS is below the algorithm minimum.");
        }

        if (algorithmSpec.maximumFps() > 0.0
            && effectiveDeliveryFps > algorithmSpec.maximumFps())
        {
            result.errors.emplace_back(
                "Effective delivery FPS exceeds the algorithm maximum.");
        }
    }

    const auto& acceptedFormats = algorithmSpec.acceptedPixelFormats();
    if (std::find(acceptedFormats.begin(), acceptedFormats.end(), profile.pixelFormat()) ==
        acceptedFormats.end())
    {
        result.errors.emplace_back("Profile pixel format is not accepted by the algorithm.");
    }

    const auto& acceptedColorSpaces = algorithmSpec.acceptedColorSpaces();
    if (std::find(acceptedColorSpaces.begin(), acceptedColorSpaces.end(), profile.colorSpace()) ==
        acceptedColorSpaces.end())
    {
        result.errors.emplace_back("Profile color space is not accepted by the algorithm.");
    }

    // No implicit assumption is made that a future normalization step will
    // allocate/copy a contiguous buffer. The current contract checks the
    // actual source property until such a guarantee is explicitly introduced.
    if (algorithmSpec.requiresContiguousMemory() && !sourceInfo.contiguousMemory)
    {
        result.errors.emplace_back("Source frame is not contiguous but the algorithm requires contiguous memory.");
    }

    return result;
}

} // namespace adaptor
