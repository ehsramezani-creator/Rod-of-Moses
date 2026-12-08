#pragma once

#include <QWidget>

namespace algorithm_management
{

// Independent management-window shell. AlgorithmManager lifetime is owned by
// the application/service composition root, never by this window.
class AlgorithmManagementWindow final : public QWidget
{
public:
    explicit AlgorithmManagementWindow(QWidget* parent = nullptr);
};

} // namespace algorithm_management
