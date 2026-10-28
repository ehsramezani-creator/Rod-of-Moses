#include "Adaptor/AdaptorWindow.h"

#include <QApplication>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    adaptor::AdaptorWindow window;
    window.show();

    return app.exec();
}
