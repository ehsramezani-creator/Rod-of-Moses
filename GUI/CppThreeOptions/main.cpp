#include <QApplication>
#include <QWidget>
#include <QVBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QPushButton>
#include <QMessageBox>
#include <QButtonGroup>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QWidget window;
    window.setWindowTitle("CppThreeOptions");
    window.resize(400, 280);

    auto *layout = new QVBoxLayout(&window);

    auto *title = new QLabel("Select Input Source");
    title->setStyleSheet("font-size: 16px; font-weight: bold;");
    layout->addWidget(title);

    auto *group = new QButtonGroup(&window);

    auto *directOption = new QRadioButton("Direct");
    auto *tightVncOption = new QRadioButton("TightVNC");
    auto *webcamOption = new QRadioButton("WEBCam");

    group->addButton(directOption, 1);
    group->addButton(tightVncOption, 2);
    group->addButton(webcamOption, 3);

    layout->addWidget(directOption);
    layout->addWidget(tightVncOption);
    layout->addWidget(webcamOption);

    auto *confirmButton = new QPushButton("Confirm");
    layout->addWidget(confirmButton);

    QObject::connect(confirmButton, &QPushButton::clicked,
                     [&window, group]() {
        if (group->checkedId() == -1) {
            QMessageBox::warning(
                &window,
                "No Selection",
                "Select Input Source"
            );
            return;
        }

        QString selectedSource = group->checkedButton()->text();

        QMessageBox::information(
            &window,
            "Input Source",
            QString("Selected Input Source: %1").arg(selectedSource)
        );
    });

    window.show();

    return app.exec();
}
