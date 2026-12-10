#pragma once

#include <QWidget>
#include <memory>

namespace algorithm_management
{
class AlgorithmManager;
class AlgorithmManagementWindow final : public QWidget
{
public:
    explicit AlgorithmManagementWindow(AlgorithmManager& manager, QWidget* parent = nullptr);
    ~AlgorithmManagementWindow() override;
private:
    class Private;
    std::unique_ptr<Private> d_;
};
} // namespace algorithm_management
