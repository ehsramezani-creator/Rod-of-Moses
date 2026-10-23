#pragma once

#include <QWidget>

namespace adaptor
{
class AdaptorWindow final : public QWidget
{
public:
    explicit AdaptorWindow(QWidget* parent = nullptr);
};
} // namespace adaptor
