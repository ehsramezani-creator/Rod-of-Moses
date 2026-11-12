#pragma once

#include "AlgorithmConnector/IAlgorithmConnector.h"
#include "AlgorithmManagement/AlgorithmModuleDescriptor.h"
#include "AlgorithmManagement/IAlgorithmConfiguration.h"
#include "AlgorithmManagement/IAlgorithmSettingsPage.h"

#include <memory>

namespace algorithm_management
{

class IAlgorithmModule
{
public:
    virtual ~IAlgorithmModule() = default;

    virtual const AlgorithmModuleDescriptor& descriptor() const noexcept = 0;

    virtual std::unique_ptr<IAlgorithmSettingsPage>
    createSettingsPage() const = 0;

    virtual std::shared_ptr<algorithm_connector::IAlgorithmConnector>
    createConnector(
        std::shared_ptr<const IAlgorithmConfiguration> configuration) const = 0;
};

} // namespace algorithm_management
