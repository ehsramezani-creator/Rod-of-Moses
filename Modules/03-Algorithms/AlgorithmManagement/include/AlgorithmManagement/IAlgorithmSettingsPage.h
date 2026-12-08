#pragma once

#include <QWidget>

#include <memory>
#include <string>

#include "AlgorithmManagement/IAlgorithmConfiguration.h"

namespace algorithm_management
{

class IAlgorithmSettingsPage
{
public:
    virtual ~IAlgorithmSettingsPage() = default;

    // The returned widget must be created on the GUI thread and parented by the caller.
    virtual QWidget* widget(QWidget* parent) = 0;

    virtual bool validate(std::string& error) const = 0;

    virtual std::shared_ptr<const IAlgorithmConfiguration>
    createConfiguration(std::string& error) const = 0;
};

} // namespace algorithm_management
