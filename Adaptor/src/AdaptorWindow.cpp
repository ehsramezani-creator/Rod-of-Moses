#include "Adaptor/AdaptorWindow.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QGroupBox>

namespace adaptor
{
AdaptorWindow::AdaptorWindow(QWidget* parent)
    : QWidget(parent, Qt::Window)
{
    setWindowTitle("Adaptor");
    resize(620, 360);
    setMinimumSize(480, 280);

    auto* layout = new QVBoxLayout(this);
    auto* title = new QLabel("Video Stream Adaptor");
    title->setStyleSheet("font-size: 20px; font-weight: bold;");
    layout->addWidget(title);

    auto* description = new QLabel(
        "The Adaptor will prepare video streams from the available "
        "input sources for the image-processing module.");
    description->setWordWrap(true);
    layout->addWidget(description);

    auto* purposeGroup = new QGroupBox("Module Purpose");
    auto* purposeLayout = new QVBoxLayout(purposeGroup);
    purposeLayout->addWidget(new QLabel(
        "Input: frames supplied by the selected source."));
    purposeLayout->addWidget(new QLabel(
        "Output: a standardized stream for image processing."));
    purposeLayout->addWidget(new QLabel(
        "Future configuration: resolution, aspect ratio, frame rate, "
        "and other stream parameters."));
    layout->addWidget(purposeGroup);

    auto* status = new QLabel(
        "Status: GUI placeholder - stream adaptation is not implemented.");
    status->setWordWrap(true);
    status->setStyleSheet("color: #9A6700;");
    layout->addWidget(status);
    layout->addStretch();

    auto* buttonLayout = new QHBoxLayout();
    buttonLayout->addStretch();
    auto* closeButton = new QPushButton("Close");
    buttonLayout->addWidget(closeButton);
    layout->addLayout(buttonLayout);

    connect(closeButton, &QPushButton::clicked,
            this, [this]() { close(); });
}
} // namespace adaptor
