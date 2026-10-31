#pragma once

#include "Adaptor/ProcessingProfile.h"

#include <string>
#include <vector>

namespace algorithm_connector
{

// Stable identity and declared input capabilities of an algorithm connector.
// This metadata does not contain scheduling or queue configuration.
struct AlgorithmDescriptor final
{
    std::string id;
    std::string displayName;
    std::string version;

    std::vector<adaptor::PixelFormat> acceptedPixelFormats;
    std::vector<adaptor::ColorSpace> acceptedColorSpaces;

    bool isValid() const noexcept
    {
        return !id.empty() && !displayName.empty();
    }

    bool accepts(adaptor::PixelFormat format,
                 adaptor::ColorSpace colorSpace) const noexcept
    {
        bool formatAccepted = acceptedPixelFormats.empty();
        for (const auto candidate : acceptedPixelFormats)
        {
            if (candidate == format)
            {
                formatAccepted = true;
                break;
            }
        }

        bool colorSpaceAccepted = acceptedColorSpaces.empty();
        for (const auto candidate : acceptedColorSpaces)
        {
            if (candidate == colorSpace)
            {
                colorSpaceAccepted = true;
                break;
            }
        }

        return formatAccepted && colorSpaceAccepted;
    }
};

} // namespace algorithm_connector
