#include "mainwindow.h"

#include <QApplication>
#include <QLibraryInfo>
#include <QTranslator>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    // la cache de bibliotecas va en AppData/Local/Videomosaico
    QApplication::setApplicationName("Videomosaico");

    // botones de los dialogos de Qt en español (Sí/No, Cancelar...)
    // desplegado con windeployqt solo esta qt_es (que ya incluye qtbase)
    QTranslator traductor;
    const QString dir = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
    if (traductor.load("qtbase_es", dir) || traductor.load("qt_es", dir))
        QApplication::installTranslator(&traductor);

    MainWindow w;
    w.show();
    return QApplication::exec();
}
