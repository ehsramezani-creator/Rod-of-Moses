#include "AlgorithmManagement/AlgorithmManagementWindow.h"

#include <QFont>
#include <QLabel>
#include <QVBoxLayout>

namespace algorithm_management
{

AlgorithmManagementWindow::AlgorithmManagementWindow(QWidget* parent)
    : QWidget(parent)
{
    setWindowFlag(Qt::Window, true);
    setWindowTitle(QStringLiteral("AlgorithmManager"));
    resize(680, 360);
    setMinimumSize(520, 280);

    auto* layout = new QVBoxLayout(this);

    auto* title = new QLabel(QStringLiteral("Algorithm Management"), this);
    QFont titleFont = title->font();
    titleFont.setPointSize(titleFont.pointSize() + 2);
    titleFont.setBold(true);
    title->setFont(titleFont);
    layout->addWidget(title);

    auto* state = new QLabel(
        QStringLiteral("The AlgorithmManager and TemplateMatching code has been "
                       "separated from Input Sources and Adaptor.\n\n"
                       "Algorithm module development will begin after the "
                       "Input Sources and Adaptor work is complete."),
        this);
    state->setWordWrap(true);
    layout->addWidget(state);
    layout->addStretch();
}

} // namespace algorithm_management
