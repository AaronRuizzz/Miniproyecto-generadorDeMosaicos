#include "mainwindow.h"
#include "core/ImageIO.h"
#include "core/LibraryCache.h"
#include "core/TileLibrary.h"
#include "ui/PanelFiltros.h"
#include "ui/HistogramPanel.h"
#include "ui/FilterDialog.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QLineEdit>
#include <QLabel>
#include <QGraphicsView>
#include <QGraphicsPixmapItem>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTimer>
#include <QThread>
#include <QToolButton>
#include <QVBoxLayout>
#include <iostream>

int main(int argc,char **argv)
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    QStandardPaths::setTestModeEnabled(true);
    std::cout << std::unitbuf;
    const int font=QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR")+"/Fonts/segoeui.ttf");
    if (font>=0) app.setFont(QFont(QFontDatabase::applicationFontFamilies(font).front(),10));
    if (argc<2) return 2;
    const QString dir=QString::fromLocal8Bit(argv[1]);
    QTimer::singleShot(15000,[&] {
        int i=0;
        for (QWidget *w:QApplication::topLevelWidgets()) {
            std::cerr << w->metaObject()->className()<<": "<<w->windowTitle().toStdString()<<'\n';
            if (w->isVisible()) w->grab().save(dir+QString("/timeout%1.png").arg(i++));
        }
        std::exit(4);
    });
    QDir().mkpath(dir);
    cv::Mat input(360,540,CV_8UC3);
    for (int y=0;y<input.rows;++y)
        for (int x=0;x<input.cols;++x)
            input.at<cv::Vec3b>(y,x)={uchar(30+x/4),uchar(20+y/2),uchar(40+(x+y)/5)};
    const QString image=dir+"/entrada.png";
    QString selectedFile=image;
    if (!writeImage(std::filesystem::path(image.toStdWString()),input)) return 3;
    MainWindow window;
    window.resize(1280,900); window.show(); app.processEvents();
    int failures=0;
    auto check=[&](bool ok,const char *message) { std::cout<<(ok?"OK ":"FALLO ")<<message<<'\n'; failures+=!ok; };
    window.findChild<QTabWidget*>("tabModos")->setCurrentIndex(2);
    auto *photoBlend = window.findChild<QComboBox*>("comboMezclaFoto");
    auto *photoOverlap = window.findChild<QSpinBox*>("spinSolapeFoto");
    window.findChild<QSpinBox*>("spinTamCeldaFoto")->setValue(32);
    check(photoOverlap->value() == 0, "Foto empieza con corte duro y solape cero");
    photoBlend->setCurrentIndex(int(Blend::Feather));
    check(photoOverlap->value() == 8, "Feathering propone 8 px para una tesela de 32 px");
    photoBlend->setCurrentIndex(int(Blend::MultiBand));
    photoBlend->setCurrentIndex(int(Blend::HardCut));
    check(photoOverlap->value() == 8, "el solape se conserva al comparar los tres modos");
    QTimer loader;
    QObject::connect(&loader,&QTimer::timeout,[&]{
        for (QWidget *w:QApplication::topLevelWidgets())
            if (auto *dialog=qobject_cast<QFileDialog*>(w)) {
                if (!dialog->isVisible()) continue;
                dialog->selectFile(selectedFile);
                if (auto *edit=dialog->findChild<QLineEdit*>("fileNameEdit")) edit->setText(selectedFile);
                QMetaObject::invokeMethod(dialog,"accept",Qt::DirectConnection);
                if (!dialog->isVisible()) loader.stop();
            }
    });
    loader.start(30);
    window.findChild<QToolButton*>("btnImagen")->click();
    app.processEvents();
    auto *category=window.findChild<QComboBox*>("comboCategoriacomboFiltroFoto");
    auto *catalog=window.findChild<QComboBox*>("comboFiltroFoto");
    auto *compare=window.findChild<QPushButton*>("btnCompararFiltroFoto");
    check(compare->isEnabled(),"histograma disponible sin filtros");
    compare->click(); app.processEvents();
    check(window.findChild<QGroupBox*>("groupHistogramas")->isVisible(),"seccion de histogramas visible");
    window.findChild<QPushButton*>("btnVolverResultado")->click();
    catalog->setCurrentIndex(catalog->findData(int(Filter::Gamma)));
    window.findChild<QPushButton*>("btnAnadirFiltroFoto")->click(); app.processEvents();
    category->setCurrentIndex(1);
    check(catalog->findData(int(Filter::Gamma))<0 && catalog->findData(int(Filter::Laplacian))>=0,"categorias separadas por identificador");
    catalog->setCurrentIndex(catalog->findData(int(Filter::Laplacian)));
    window.findChild<QPushButton*>("btnAnadirFiltroFoto")->click(); app.processEvents();
    auto panels=window.findChildren<PanelFiltros*>();
    PanelFiltros *photo=nullptr;
    for (auto *panel:panels) if (panel->pasos().size()==2) photo=panel;
    check(photo && photo->pasos()[0].filter==Filter::Gamma && photo->pasos()[1].filter==Filter::Laplacian,"cadena estable tras cambiar de categoria");
    QTimer editor;
    QObject::connect(&editor,&QTimer::timeout,[&] {
        auto *dialog=window.findChild<QDialog*>("dialogParametrosFiltro");
        if (!dialog) return;
        dialog->findChild<QDoubleSpinBox*>("parametro0")->setValue(.5);
        dialog->grab().save(dir+"/parametros.png");
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click(); editor.stop();
    });
    editor.start(30);
    window.findChild<QToolButton*>("btnAjustarFiltro0")->click(); app.processEvents();
    check(photo && photo->pasos()[0].values[0]==.5,"edicion de gamma guardada");
    compare->click(); app.processEvents();
    window.findChild<QSlider*>("sliderDivision")->setValue(500);
    window.findChild<QComboBox*>("comboCanalHistograma")->setCurrentIndex(4);
    auto *scroll=window.findChild<QScrollArea*>("scrollFoto");
    if (scroll) scroll->ensureWidgetVisible(compare);
    app.processEvents(); window.grab().save(dir+"/comparacion.png");
    window.findChild<QComboBox*>("comboModoComparar")->setCurrentIndex(1);
    app.processEvents(); window.grab().save(dir+"/pasos.png");
    check(window.findChild<QGroupBox*>("groupHistogramas")->isVisible(),"histogramas tambien en paso a paso");
    window.findChild<QPushButton*>("btnQuitarFiltroFoto")->click(); app.processEvents();
    compare->click(); app.processEvents();
    check(photo && photo->pasos().empty() && window.findChild<QGroupBox*>("groupHistogramas")->isVisible(),"quitar todos y volver al histograma");
    window.resize(1000,700); app.processEvents(); window.grab().save(dir+"/compacta.png");

    {
    FilterDialog alpha(defaultFilterStep(Filter::Alpha),&window);
    alpha.show(); app.processEvents();
    loader.start(30); alpha.findChild<QPushButton*>("btnSegundaImagen")->click();
    loader.start(30); alpha.findChild<QPushButton*>("btnMascaraAlfa")->click();
    alpha.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    check(alpha.result()==QDialog::Accepted && !alpha.resultStep().image.empty() && alpha.resultStep().mask.type()==CV_8UC1,
          "carga de segunda imagen y mascara alfa");
    }

    const QString video=dir+"/entrada.avi";
    cv::VideoWriter writer(videoOutArg(std::filesystem::path(video.toStdWString())),cv::CAP_OPENCV_MJPEG,
                           cv::VideoWriter::fourcc('M','J','P','G'),10,input.size());
    for (int i=0;i<8;++i) {
        cv::Mat frame;
        input.convertTo(frame, -1, 1.0, i * 8);
        writer.write(frame);
    }
    writer.release(); selectedFile=video;

    const std::filesystem::path videoPath(video.toStdWString());
    TileLibrary library;
    library.info.params.tileSize = 32;
    library.info.params.maxTiles = 3;
    LibraryCache::fillVideoInfo(videoPath, library.info);
    library.tiles = {
        {0, cv::Mat(32, 32, CV_8UC3, cv::Scalar(30, 20, 40))},
        {1, cv::Mat(32, 32, CV_8UC3, cv::Scalar(110, 95, 125))},
        {2, cv::Mat(32, 32, CV_8UC3, cv::Scalar(160, 195, 210))}
    };
    library.computeDescriptors();
    library.computeStats();
    const auto cachePath = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/bibliotecas";
    LibraryCache cache(std::filesystem::path(cachePath.toStdWString()));
    const auto stored = cache.libraryDir(videoPath, library.info.params);
    library.save(stored);

    auto *tabs = window.findChild<QTabWidget*>("tabModos");
    tabs->setCurrentIndex(0);
    loader.start(30);
    window.findChild<QToolButton*>("btnVideoA")->click();
    tabs->setCurrentIndex(2);
    window.findChild<QSpinBox*>("spinColumnasFoto")->setValue(8);
    auto *generatePhoto = window.findChild<QPushButton*>("btnGenerarFoto");
    check(generatePhoto->isEnabled(), "Foto puede generar con la biblioteca de prueba");
    if (generatePhoto->isEnabled()) {
        auto waitForPhoto = [&] {
            while (!generatePhoto->isEnabled()) {
                app.processEvents();
                QThread::msleep(1);
            }
        };
        auto photoShown = [&] {
            const auto *view = window.findChild<QGraphicsView*>("vistaPrincipal");
            for (auto *item : view->scene()->items())
                if (auto *pixmap = qgraphicsitem_cast<QGraphicsPixmapItem*>(item))
                    return pixmap->pixmap().toImage();
            return QImage{};
        };
        generatePhoto->click();
        waitForPhoto();
        const QImage hardCut = photoShown();
        photoBlend->setCurrentIndex(int(Blend::Feather));
        check(!generatePhoto->isEnabled() && !photoBlend->isEnabled(), "cambiar mezcla inicia otra generacion y bloquea los ajustes");
        waitForPhoto();
        const QImage feather = photoShown();
        check(!hardCut.isNull() && feather.size() == hardCut.size() && feather != hardCut,
              "se muestra el nuevo mosaico sin cambiar su tamano");
        photoBlend->setCurrentIndex(int(Blend::MultiBand));
        waitForPhoto();
        const QImage multiBand = photoShown();
        check(multiBand.size() == hardCut.size() && multiBand != feather && multiBand != hardCut,
              "la vista se actualiza tambien con multibanda");
    }

    window.findChild<QTabWidget*>("tabModos")->setCurrentIndex(1);
    auto *videoBlend = window.findChild<QComboBox*>("comboMezclaVideo");
    auto *videoOverlap = window.findChild<QSpinBox*>("spinSolapeVideo");
    videoBlend->setCurrentIndex(int(Blend::MultiBand));
    check(videoOverlap->value() == 8, "Multibanda en Video propone el mismo solape que en Foto");
    {
        const QSignalBlocker bloqueo(photoBlend);
        photoBlend->setCurrentIndex(int(Blend::Feather));
    }
    photoOverlap->setValue(0);
    window.findChild<QPushButton*>("btnAjustesFoto")->click();
    check(videoBlend->currentIndex() == int(Blend::Feather) && videoOverlap->value() == 0,
          "copiar ajustes mantiene un solape cero explicito");
    window.findChild<QSpinBox*>("spinColumnasVideo")->setValue(8);
    window.findChild<QSpinBox*>("spinTamCeldaVideo")->setValue(8);
    loader.start(30); window.findChild<QToolButton*>("btnVideoB")->click();
    check(!window.findChild<QToolButton*>("btnVideoB")->isEnabled(),"carga de video en segundo plano");
    while (!window.findChild<QToolButton*>("btnVideoB")->isEnabled()) {
        app.processEvents(); QThread::msleep(1);
    }

    auto *view=window.findChild<QGraphicsView*>("vistaPrincipal");
    check(view && !view->scene()->items().empty(),"previa visible al terminar la carga");
    auto *videoPlay = window.findChild<QToolButton*>("btnPlay");
    auto *timeline = window.findChild<QSlider*>("sliderTiempo");
    const auto shownVideoFrame = [view] {
        for (auto *item : view->scene()->items())
            if (auto *pixmap = qgraphicsitem_cast<QGraphicsPixmapItem*>(item))
                return pixmap->pixmap().toImage();
        return QImage{};
    };
    const auto waitForVideo = [&] {
        QEventLoop wait;
        QTimer::singleShot(250, &wait, &QEventLoop::quit);
        wait.exec();
    };
    const QImage firstFrame = shownVideoFrame();
    check(videoPlay->isEnabled() && timeline->isEnabled() && timeline->maximum() == 7,
          "video original listo para reproducir antes de generar");
    videoPlay->click();
    waitForVideo();
    check(timeline->value() > 0 && shownVideoFrame() != firstFrame,
          "reproducir el original avanza y muestra otros fotogramas");
    videoPlay->click();
    const int paused = timeline->value();
    waitForVideo();
    check(timeline->value() == paused, "pausar el original conserva el fotograma");
    timeline->setValue(timeline->maximum());
    check(shownVideoFrame() != firstFrame, "la barra permite saltar al final del original");
    videoPlay->click();
    check(timeline->value() == 0 && shownVideoFrame() == firstFrame,
          "reproducir al final vuelve al primer fotograma del original");
    videoPlay->click();

    const QString previousVideo=window.findChild<QLineEdit*>("editVideoB")->text();
    loader.start(30); window.findChild<QToolButton*>("btnVideoB")->click();
    window.findChild<QPushButton*>("btnCancelar")->click();
    while (!window.findChild<QToolButton*>("btnVideoB")->isEnabled()) {
        app.processEvents(); QThread::msleep(1);
    }
    check(window.findChild<QLabel*>("labelEtapa")->text()=="Cancelado"
          && window.findChild<QLineEdit*>("editVideoB")->text()==previousVideo,
          "cancelar otra carga conserva el video anterior");
    auto *videoCatalog=window.findChild<QComboBox*>("comboFiltroVideo");
    videoCatalog->setCurrentIndex(videoCatalog->findData(int(Filter::Gamma)));
    window.findChild<QPushButton*>("btnAnadirFiltroVideo")->click();
    auto *videoCompare=window.findChild<QPushButton*>("btnCompararFiltroVideo");
    check(videoCompare->isEnabled(),"comparacion disponible sobre la previa del video");
    videoCompare->click(); app.processEvents();
    check(window.findChild<QGroupBox*>("groupHistogramas")->isVisible(),"histograma visible en video");
    window.resize(1280,900); app.processEvents(); window.grab().save(dir+"/video.png");

    selectedFile=image;
    auto *videoCategory=window.findChild<QComboBox*>("comboCategoriacomboFiltroVideo");
    videoCategory->setCurrentIndex(1);
    videoCatalog->setCurrentIndex(videoCatalog->findData(int(Filter::Transition)));
    QTimer transitionEditor;
    QObject::connect(&transitionEditor,&QTimer::timeout,[&] {
        auto *dialog=window.findChild<QDialog*>("dialogParametrosFiltro");
        if (!dialog || !dialog->isVisible()) return;
        transitionEditor.stop();
        loader.start(30); dialog->findChild<QPushButton*>("btnSegundaImagen")->click();
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    transitionEditor.start(30);
    window.findChild<QPushButton*>("btnAnadirFiltroVideo")->click();
    app.processEvents();
    auto *play=window.findChild<QToolButton*>("btnReproducirTransicion");
    check(play!=nullptr,"control de reproduccion de la transicion");
    if (play) {
        play->click();
        QEventLoop wait;
        QTimer::singleShot(3600,&wait,&QEventLoop::quit); wait.exec();
        bool finished=false;
        for (auto *panel:panels)
            for (const auto &step:panel->pasos())
                if (step.filter==Filter::Transition) finished=step.values[0]==100;
        check(finished,"transicion animada alcanza la segunda imagen");
    }
    window.close();
    LibraryCache::remove(stored);
    std::cout<<(failures?"Hay fallos":"Interfaz correcta")<<'\n';
    return failures?1:0;
}
