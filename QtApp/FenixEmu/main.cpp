#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    // Where QSettings keeps the last used values
    QApplication::setOrganizationName(QStringLiteral("FenixEmu"));
    QApplication::setApplicationName(QStringLiteral("FenixEmu"));
    MainWindow w;
    w.show();
    return QApplication::exec();
}
