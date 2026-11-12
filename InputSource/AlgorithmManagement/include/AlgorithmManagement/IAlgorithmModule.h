#pragma once

#include "AlgorithmConnector/IAlgorithmConnector.h"
#include "AlgorithmManagement/AlgorithmModuleDescriptor.h"
#include "AlgorithmManagement/IAlgorithmConfiguration.h"
#include "AlgorithmManagement/IAlgorithmSettingsPage.h"

#include <memory>
#include <string>

namespace algorithm_management
{

class IAlgorithmModule
{
public:
    virtual ~IAlgorithmModule() = default;

    virtual const AlgorithmModuleDescriptor& descriptor() const noexcept = 0;

    // Non-GUI validation used by AlgorithmManager. Modules may override this
    // to validate algorithm-specific fields without creating a QWidget.
    virtual bool validateConfiguration(
        const IAlgorithmConfiguration& configuration,
        std::string& error) const
    {
        error.clear();
        if (configuration.typeId() != descriptor().id ||
            configuration.schemaVersion() == 0)
        {
            error = "Configuration type or schema version is incompatible with this module.";
            return false;
        }
        return true;
    }

    virtual std::unique_ptr<IAlgorithmSettingsPage>
    createSettingsPage() const = 0;

    virtual std::shared_ptr<algorithm_connector::IAlgorithmConnector>
    createConnector(
        std::shared_ptr<const IAlgorithmConfiguration> configuration) const = 0;
};

} // namespace algorithm_management
