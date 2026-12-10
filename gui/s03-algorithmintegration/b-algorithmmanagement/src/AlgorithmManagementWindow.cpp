#include "AlgorithmManagement/AlgorithmManagementWindow.h"
#include "AlgorithmManagement/AlgorithmManager.h"
#include "TemplateMatching/TemplateMatchingModule.h"
#include "TemplateMatching/TemplateMatchingOutputV2.h"

#include <QFileDialog>
#include <QFont>
#include <QLabel>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

#include <opencv2/imgcodecs.hpp>

#include <memory>
#include <string>

namespace algorithm_management
{
class AlgorithmManagementWindow::Private
{
public:
    AlgorithmManager* manager = nullptr;
    QLabel* imagePath = nullptr;
    QLabel* status = nullptr;
    QPushButton* enable = nullptr;
    QPushButton* disable = nullptr;
    std::shared_ptr<const templatematching::TemplateMatchingConfiguration> configuration;
};

AlgorithmManagementWindow::AlgorithmManagementWindow(AlgorithmManager& manager, QWidget* parent)
    : QWidget(parent), d_(std::make_unique<Private>())
{
    d_->manager = &manager;
    setWindowFlag(Qt::Window, true);
    setWindowTitle(QStringLiteral("Algorithm Management"));
    resize(620, 300);
    auto* layout = new QVBoxLayout(this);

    auto* title = new QLabel(QStringLiteral("OpenCV Template Matching"), this);
    QFont font = title->font();
    font.setBold(true);
    font.setPointSize(font.pointSize() + 2);
    title->setFont(font);
    layout->addWidget(title);

    d_->imagePath = new QLabel(QStringLiteral("Reference image: not selected"), this);
    d_->imagePath->setWordWrap(true);
    layout->addWidget(d_->imagePath);

    auto* choose = new QPushButton(QStringLiteral("Choose reference image…"), this);
    layout->addWidget(choose);
    d_->enable = new QPushButton(QStringLiteral("Enable algorithm"), this);
    d_->enable->setEnabled(false);
    layout->addWidget(d_->enable);
    d_->disable = new QPushButton(QStringLiteral("Disable algorithm"), this);
    d_->disable->setEnabled(false);
    layout->addWidget(d_->disable);

    d_->status = new QLabel(QStringLiteral("Waiting for a reference image."), this);
    d_->status->setWordWrap(true);
    layout->addWidget(d_->status);
    layout->addStretch();

    connect(choose, &QPushButton::clicked, this, [this]
    {
        const auto path = QFileDialog::getOpenFileName(this,
            QStringLiteral("Select Template Image"), {},
            QStringLiteral("Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff)"));
        if (path.isEmpty())
            return;
        const auto image = cv::imread(path.toStdString(), cv::IMREAD_COLOR);
        if (image.empty())
        {
            d_->status->setText(QStringLiteral("Could not load the selected image."));
            return;
        }
        d_->configuration = std::make_shared<const templatematching::TemplateMatchingConfiguration>(image);
        d_->imagePath->setText(QStringLiteral("Reference image: %1").arg(path));
        d_->enable->setEnabled(true);
        d_->status->setText(QStringLiteral("Reference image loaded (%1 × %2).")
            .arg(image.cols).arg(image.rows));
    });

    connect(d_->enable, &QPushButton::clicked, this, [this]
    {
        if (!d_->configuration)
            return;
        std::string error;
        QPointer<AlgorithmManagementWindow> guard(this);
        const bool enabled = d_->manager->enable(
            templatematching::TemplateMatchingModuleId, d_->configuration, {},
            [guard](AlgorithmManager::ImmutableExecution execution)
            {
                if (!guard || !execution)
                    return;
                const auto output = std::dynamic_pointer_cast<
                    const templatematching::TemplateMatchingOutputV2>(execution->output);
                const QString message = output
                    ? QStringLiteral("%1 — score: %2, rectangle: (%3, %4, %5, %6)")
                        .arg(output->state == templatematching::TemplateMatchState::Matched
                            ? QStringLiteral("MATCH") : QStringLiteral("NO MATCH"))
                        .arg(output->score, 0, 'f', 4)
                        .arg(output->rectangle.x).arg(output->rectangle.y)
                        .arg(output->rectangle.width).arg(output->rectangle.height)
                    : QString::fromStdString(execution->result.message);
                QMetaObject::invokeMethod(guard, [guard, message]
                {
                    if (guard)
                        guard->d_->status->setText(message);
                }, Qt::QueuedConnection);
            }, error);
        if (!enabled)
        {
            d_->status->setText(QString::fromStdString(error));
            return;
        }
        d_->enable->setEnabled(false);
        d_->disable->setEnabled(true);
        d_->status->setText(QStringLiteral("Algorithm enabled; waiting for S02 frames…"));
    });

    connect(d_->disable, &QPushButton::clicked, this, [this]
    {
        std::string error;
        if (!d_->manager->disable(templatematching::TemplateMatchingModuleId, error))
        {
            d_->status->setText(QString::fromStdString(error));
            return;
        }
        d_->enable->setEnabled(static_cast<bool>(d_->configuration));
        d_->disable->setEnabled(false);
        d_->status->setText(QStringLiteral("Algorithm disabled."));
    });
}

AlgorithmManagementWindow::~AlgorithmManagementWindow() = default;
} // namespace algorithm_management
