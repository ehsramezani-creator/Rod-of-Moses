#pragma once

#include <cstdint>
#include <string_view>

namespace algorithm_connector
{

// Immutable base contract for algorithm-specific result payloads.
class IAlgorithmOutput
{
public:
    virtual ~IAlgorithmOutput() = default;

    // Stable identifier understood by the matching output consumer.
    virtual std::string_view typeId() const noexcept = 0;

    // Schema version for validating the concrete payload layout.
    virtual std::uint32_t schemaVersion() const noexcept = 0;
};

} // namespace algorithm_connector
