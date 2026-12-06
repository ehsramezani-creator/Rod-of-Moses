#pragma once

#include <cstdint>
#include <string>

namespace algorithm_management
{

inline constexpr std::uint32_t AlgorithmManagementApiVersion = 1;

struct AlgorithmModuleDescriptor final
{
    std::string id;
    std::string displayName;
    std::string moduleVersion;
    std::uint32_t requiredApiVersion = AlgorithmManagementApiVersion;

    bool isValid() const noexcept
    {
        return !id.empty() && !displayName.empty() && !moduleVersion.empty();
    }
};

} // namespace algorithm_management
