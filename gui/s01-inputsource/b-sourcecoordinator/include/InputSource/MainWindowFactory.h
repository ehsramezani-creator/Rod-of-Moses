#pragma once

#include <QWidget>

#include <functional>

namespace input_source_ui
{

// Creates the S01 input-source window. The application composition layer
// supplies the action used to open the next Stage's management UI.
QWidget* createMainWindow(std::function<void()> onOpenAlgorithmManager);

} // namespace input_source_ui
