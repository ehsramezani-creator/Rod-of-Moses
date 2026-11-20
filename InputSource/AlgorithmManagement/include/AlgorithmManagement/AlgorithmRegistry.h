#pragma once

#include "AlgorithmManagement/IAlgorithmModule.h"

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <shared_mutex>
#include <vector>

namespace algorithm_management
{

class AlgorithmRegistry final
{
public:
    bool registerModule(
        std::shared_ptr<const IAlgorithmModule> module,
        std::string& error);

    std::shared_ptr<const IAlgorithmModule>
    find(std::string_view moduleId) const noexcept;

    std::vector<AlgorithmModuleDescriptor> descriptors() const;

    std::size_t size() const noexcept;

private:
    // Registration is synchronized with concurrent lookups/enumeration.
    // std::map preserves deterministic ID ordering.
    mutable std::shared_mutex mutex_;
    std::map<std::string, std::shared_ptr<const IAlgorithmModule>, std::less<>> modules_;
};

} // namespace algorithm_management
