#pragma once

#include "S01ToS02ContractPublisher.h"

#include <QWidget>

#include <functional>

namespace input_source_ui
{

// Application Composition owns the independent Stage windows. S01 exposes
// only generic handoff-state and reset operations to that composition.
struct MainWindowHandle
{
    QWidget* window = nullptr;
    std::function<void()> resetDownstreamHandoff;
};

MainWindowHandle createMainWindow(
    std::function<void()> onOpenAlgorithmManager,
    std::function<void(bool)> onDownstreamHandoffChanged,
    inputsource::S01ToS02ContractPublisher::EventHandler publishEvent);

} // namespace input_source_ui
