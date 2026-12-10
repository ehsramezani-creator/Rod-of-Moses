#include <QApplication>
#include <QPointer>

#include "AlgorithmManagement/AlgorithmManagementWindow.h"
#include "InputSource/MainWindowFactory.h"

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    QWidget* inputSourceWindow = nullptr;
    QPointer<algorithm_management::AlgorithmManagementWindow> algorithmWindow;

    inputSourceWindow = input_source_ui::createMainWindow([&]()
    {
        if (!algorithmWindow)
            algorithmWindow =
                new algorithm_management::AlgorithmManagementWindow(inputSourceWindow);

        algorithmWindow->show();
        algorithmWindow->raise();
        algorithmWindow->activateWindow();
    });

    inputSourceWindow->show();
    return app.exec();
}
