#pragma once

#include "RodOfMoses/Contracts/S02ToS03/FrameV1.h"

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

    std::vector<rod::contracts::s02s03::PixelFormatV1> acceptedPixelFormats;
    std::vector<rod::contracts::s02s03::ColorSpaceV1> acceptedColorSpaces;

    bool isValid() const noexcept
    {
        return !id.empty() && !displayName.empty();
    }

    bool accepts(rod::contracts::s02s03::PixelFormatV1 format,
                 rod::contracts::s02s03::ColorSpaceV1 colorSpace) const noexcept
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
