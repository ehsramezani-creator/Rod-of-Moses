#pragma once

#include "S01ToS02ContractPublisher.h"

#include <QWidget>

#include <functional>

class QPushButton;

namespace input_source_ui
{

// Application Composition owns the downstream panel and supplies S01's
// producer callback. S01 receives only an opaque widget and reset control.
QWidget* createMainWindow(
    std::function<void()> onOpenAlgorithmManager,
    QWidget* downstreamPanel,
    QPushButton* downstreamResetButton,
    inputsource::S01ToS02ContractPublisher::EventHandler publishEvent);

} // namespace input_source_ui
