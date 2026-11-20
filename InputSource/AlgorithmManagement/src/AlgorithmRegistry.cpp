#include "AlgorithmManagement/AlgorithmRegistry.h"

#include "AlgorithmManagement/AlgorithmModuleDescriptor.h"

#include <mutex>

namespace algorithm_management
{

bool AlgorithmRegistry::registerModule(
    std::shared_ptr<const IAlgorithmModule> module,
    std::string& error)
{
    error.clear();
    std::unique_lock lock(mutex_);

    if (!module)
    {
        error = "Algorithm module must not be null.";
        return false;
    }

    const auto& descriptor = module->descriptor();
    if (!descriptor.isValid())
    {
        error = "Algorithm module descriptor is invalid.";
        return false;
    }

    if (descriptor.requiredApiVersion != AlgorithmManagementApiVersion)
    {
        error = "Algorithm module requires an incompatible AlgorithmManagement API version.";
        return false;
    }

    if (modules_.find(descriptor.id) != modules_.end())
    {
        error = "An algorithm module with this ID is already registered.";
        return false;
    }

    modules_.emplace(descriptor.id, std::move(module));
    return true;
}

std::shared_ptr<const IAlgorithmModule>
AlgorithmRegistry::find(std::string_view moduleId) const noexcept
{
    std::shared_lock lock(mutex_);
    const auto it = modules_.find(moduleId);
    return it == modules_.end() ? nullptr : it->second;
}

std::vector<AlgorithmModuleDescriptor> AlgorithmRegistry::descriptors() const
{
    std::shared_lock lock(mutex_);
    std::vector<AlgorithmModuleDescriptor> result;
    result.reserve(modules_.size());

    for (const auto& [id, module] : modules_)
    {
        (void)id;
        result.push_back(module->descriptor());
    }

    return result;
}

std::size_t AlgorithmRegistry::size() const noexcept
{
    std::shared_lock lock(mutex_);
    return modules_.size();
}

} // namespace algorithm_management
