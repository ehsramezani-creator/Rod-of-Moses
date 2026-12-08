#pragma once

#include <cstdint>
#include <string_view>

namespace algorithm_management
{

class IAlgorithmConfiguration
{
public:
    virtual ~IAlgorithmConfiguration() = default;

    virtual std::string_view typeId() const noexcept = 0;
    virtual std::uint32_t schemaVersion() const noexcept = 0;
};

} // namespace algorithm_management
