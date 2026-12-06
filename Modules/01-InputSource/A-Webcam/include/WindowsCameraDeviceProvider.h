#pragma once

#include <string>
#include <vector>

// Windows-only enumeration of camera devices using their system-provided
// symbolic links. This provider is independent of device brand and does not
// assume that OpenCV camera indices are stable identifiers.
class WindowsCameraDeviceProvider
{
public:
    struct Device
    {
        std::string displayName;
        std::string symbolicLink;
    };

    // Returns an empty list if Media Foundation cannot enumerate devices.
    [[nodiscard]] static std::vector<Device> enumerate();
};
