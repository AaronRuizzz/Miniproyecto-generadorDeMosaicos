#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "core/ImageIO.h"
#include "core/LibraryCache.h"
#include "core/TileLibrary.h"
#include "ui/CamaraDialog.h"
#include "ui/ImageView.h"
#include "ui/PanelFiltros.h"
#include "ui/HistogramPanel.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLockFile>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace fs = std::filesystem;

namespace {

constexpr double kMemoriaAviso = 1500.0; // MB: a partir de aqui se avisa y se pregunta
constexpr int kLadoAviso = 8192;         // px: mas grande se pregunta antes de generar
constexpr int kLadoMaximo = 16384;       // px: mas grande no se puede mostrar
constexpr double kFragmentoLargo = 10.0; // s: a partir de aqui se avisa de que tardara
constexpr int kTeselasFlann = 10000;     // con mas teselas se busca con FLANN por defecto

fs::path aRuta(const QString &s)
{
    return fs::path(s.toStdWString());
}

QString aTexto(const fs::path &p)
{
    return QString::fromStdWString(p.wstring());
}

QString formatoTiempo(double segundos)
{
    const int s = static_cast<int>(segundos + 0.5);
    return QString("%1:%2").arg(s / 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
}

QString nTeselas(int n)
{
    return n == 1 ? QObject::tr("1 tesela") : QObject::tr("%1 teselas").arg(n);
}

QString decimal(double v, int d = 1)
{
    return QLocale().toString(v, 'f', d);
}

QString resumen(const ExtractionParams &p, int teselas, int version)
{
    QString txt = QObject::tr("%1 px · %2").arg(p.tileSize).arg(nTeselas(teselas));
    if (!p.dropDuplicates)
        txt += QObject::tr(" · con repetidas");
    if (version < 2)
        txt += QObject::tr(" · antigua");
    return txt;
}

// dentro de un scroll qt no le da a las etiquetas de varias lineas el alto que necesitan
void ajustarAlto(QLabel *l)
{
    l->setMinimumHeight(0);
    const int alto = l->heightForWidth(std::max(l->width(), 200));
    if (alto > 0)
        l->setMinimumHeight(alto);
}

void ponerAviso(QLabel *l, const QString &txt, bool aviso)
{
    l->setText(txt);
    l->setStyleSheet(aviso ? "color: #e0a030;" : QString());
    ajustarAlto(l);
}

void sugerirSolape(int mezcla, const QSpinBox *tamano, QSpinBox *solape)
{
    if (static_cast<Blend>(mezcla) != Blend::HardCut && solape->value() == 0) {
        const QSignalBlocker bloqueo(solape);
        solape->setValue(std::clamp(tamano->value() / 4, 1, 16));
    }
}

// lo que saldra con estos ajustes (lo mismo en Foto y en Video). origen vacio = aun no hay imagen/video
QString textoTamano(const MosaicParams &p, int solapePedido, cv::Size origen, int teselaBib, bool video, bool &aviso)
{
    QString txt;
    cv::Size tam(p.cellSize + (p.columns - 1) * (p.cellSize - p.overlap), 0);
    if (origen.empty()) {
        txt = QObject::tr("Cada fila tendrá %1 teselas de %2 px (%3 px de ancho)").arg(p.columns).arg(p.cellSize).arg(tam.width);
    } else {
        tam = video ? videoMosaicSize(origen, p, p.cellSize) : mosaicSize(origen, p.columns, p.cellSize, p.overlap);
        const int cols = static_cast<int>(gridPositions(tam.width, p.cellSize, p.overlap).size());
        const int filas = static_cast<int>(gridPositions(tam.height, p.cellSize, p.overlap).size());
        txt = (video ? QObject::tr("Cada fotograma: %1 × %2 teselas de %3 px = %4 × %5 px")
                     : QObject::tr("Resultado: %1 × %2 teselas de %3 px = %4 × %5 px"))
                  .arg(cols)
                  .arg(filas)
                  .arg(p.cellSize)
                  .arg(tam.width)
                  .arg(tam.height);
    }
    if (p.overlap < solapePedido)
        txt += QObject::tr("\nEl solape se queda en %1 px (como mucho media tesela).").arg(p.overlap);
    if (p.overlap == 0 && p.blend != Blend::HardCut)
        txt += QObject::tr("\nSin solapamiento la mezcla no cambia nada: sube el solapamiento.");
    aviso = false;
    if (teselaBib > 0 && p.cellSize > teselaBib) {
        txt += QObject::tr("\nLas teselas de la biblioteca son de %1 px: al agrandarlas se verán algo borrosas. "
                           "Para más nitidez crea una biblioteca con teselas más grandes.")
                   .arg(teselaBib);
        aviso = true;
    }
    if (std::max(tam.width, tam.height) > kLadoAviso) {
        txt += video ? QObject::tr("\nEs un vídeo muy grande: cada fotograma tardará más y ocupará mucho.")
                     : QObject::tr("\nEs una imagen muy grande: tardará más y ocupará mucha memoria.");
        aviso = true;
    }
    return txt;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_timer(new QTimer(this))
{
    ui->setupUi(this);
    m_vista = new ImageView(ui->vistaPrincipal);
    m_vistaFiltro = new ImageView(ui->vistaFiltro);
    m_histogramas = new HistogramPanel(ui->pageFiltro);
    ui->layoutPageFiltro->addWidget(m_histogramas);
    m_filtrosFoto = new PanelFiltros({ui->groupFiltrosFoto, ui->comboFiltroFoto, ui->btnAnadirFiltroFoto, ui->labelSinFiltrosFoto,
                                      ui->listFiltrosFoto, ui->btnCompararFiltroFoto, ui->btnQuitarFiltroFoto},
                                     this);
    m_filtrosVideo = new PanelFiltros({ui->groupFiltrosVideo, ui->comboFiltroVideo, ui->btnAnadirFiltroVideo, ui->labelSinFiltrosVideo,
                                       ui->listFiltrosVideo, ui->btnCompararFiltroVideo, ui->btnQuitarFiltroVideo},
                                      this);

    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/bibliotecas";
    m_cache = std::make_unique<LibraryCache>(aRuta(cache));
    m_ultimaCarpeta = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    // los videos generados van a una carpeta temporal propia (se borra al cerrar)
    m_dirTrabajo = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/Videomosaico_"
                   + QString::number(QCoreApplication::applicationPid());
    limpiarTemporalesViejos();

    ui->statusbar->showMessage(tr("OpenCV %1").arg(QString::fromStdString(cv::getVersionString())));

    // biblioteca
    connect(ui->btnVideoA, &QToolButton::clicked, this, &MainWindow::elegirVideoA);
    connect(ui->actionAbrirVideoA, &QAction::triggered, this, [this] {
        ui->tabModos->setCurrentWidget(ui->tabBiblioteca);
        elegirVideoA();
    });
    connect(ui->btnCamaraA, &QToolButton::clicked, this, &MainWindow::abrirCamara);
    connect(ui->actionCamara, &QAction::triggered, this, &MainWindow::abrirCamara);
    connect(ui->listBibliotecas, &QListWidget::itemSelectionChanged, this, &MainWindow::seleccionarBiblioteca);
    connect(ui->btnCrearBiblioteca, &QPushButton::clicked, this, &MainWindow::crearBiblioteca);
    connect(ui->btnEliminarBiblioteca, &QPushButton::clicked, this, &MainWindow::eliminarBiblioteca);
    connect(ui->btnVerTeselas, &QPushButton::clicked, this, &MainWindow::verTeselas);
    connect(ui->spinTamTesela, &QSpinBox::valueChanged, this, &MainWindow::actualizarEstimacion);
    connect(ui->spinMaxTeselas, &QSpinBox::valueChanged, this, &MainWindow::actualizarEstimacion);
    connect(ui->checkTodasTeselas, &QCheckBox::toggled, this, &MainWindow::actualizarEstimacion);

    // fotomosaico
    connect(ui->btnImagen, &QToolButton::clicked, this, &MainWindow::elegirImagen);
    connect(ui->actionAbrirImagen, &QAction::triggered, this, &MainWindow::elegirImagen);
    connect(ui->btnGenerarFoto, &QPushButton::clicked, this, &MainWindow::generarFotomosaico);
    for (QSpinBox *s : {ui->spinColumnasFoto, ui->spinTamCeldaFoto, ui->spinSolapeFoto})
        connect(s, &QSpinBox::valueChanged, this, &MainWindow::actualizarTamResultado);
    connect(ui->comboMezclaFoto, &QComboBox::currentIndexChanged, this, [this](int i) {
        sugerirSolape(i, ui->spinTamCeldaFoto, ui->spinSolapeFoto);
        actualizarTamResultado();
        if (!m_mosaico.empty())
            generarFotomosaico();
    });

    // videomosaico
    connect(ui->btnVideoB, &QToolButton::clicked, this, &MainWindow::elegirVideoB);
    connect(ui->actionAbrirVideoB, &QAction::triggered, this, [this] {
        ui->tabModos->setCurrentWidget(ui->tabVideomosaico);
        elegirVideoB();
    });
    // al escribir el inicio a mano solo se busca en B al terminar (no con cada tecla)
    ui->dspinInicio->setKeyboardTracking(false);
    connect(ui->dspinInicio, &QDoubleSpinBox::valueChanged, this, &MainWindow::inicioCambiado);
    for (QDoubleSpinBox *s : {ui->dspinInicio, ui->dspinDuracion})
        connect(s, &QDoubleSpinBox::valueChanged, this, &MainWindow::actualizarFragmento);
    connect(ui->spinFps, &QSpinBox::valueChanged, this, &MainWindow::actualizarFragmento);
    for (QSpinBox *s : {ui->spinColumnasVideo, ui->spinTamCeldaVideo, ui->spinSolapeVideo})
        connect(s, &QSpinBox::valueChanged, this, &MainWindow::actualizarTamVideo);
    connect(ui->comboMezclaVideo, &QComboBox::currentIndexChanged, this, [this](int i) {
        sugerirSolape(i, ui->spinTamCeldaVideo, ui->spinSolapeVideo);
        actualizarTamVideo();
    });
    connect(ui->btnAjustesFoto, &QPushButton::clicked, this, &MainWindow::copiarAjustesFoto);
    connect(ui->btnGenerarVideo, &QPushButton::clicked, this, &MainWindow::generarVideo);
    connect(ui->btnExportarVideo, &QPushButton::clicked, this, &MainWindow::exportarVideo);
    connect(ui->actionExportarVideo, &QAction::triggered, this, &MainWindow::exportarVideo);
    connect(ui->btnPlay, &QToolButton::clicked, this, [this] { reproducir(!m_timer->isActive()); });
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (!m_hayVideo) {
            const int siguiente = m_fotogramaB + 1;
            m_finPrevia = (m_infoVideoB.frames > 0 && siguiente >= m_infoVideoB.frames) || !mostrarPreviaB(siguiente);
            if (m_finPrevia)
                reproducir(false);
        } else if (!mostrarFotograma(m_fotograma + 1)) {
            reproducir(false);
        }
    });
    connect(ui->sliderTiempo, &QSlider::valueChanged, this, [this](int v) {
        reproducir(false);
        if (!m_hayVideo) {
            if (!mostrarPreviaB(v))
                actualizarPosicionVideo(m_fotogramaB, m_infoVideoB.frames, m_infoVideoB.fps);
        } else if (!mostrarFotograma(v)) {
            actualizarPosicionVideo(m_fotograma, m_numFotogramas, m_resumenVideo.fps);
        }
    });

    // vista
    connect(ui->tabModos, &QTabWidget::currentChanged, this, [this] {
        reproducir(false);
        // la comparacion abierta es de otra pestaña: se vuelve al resultado
        const PanelFiltros *propio = modoVideo() ? m_filtrosVideo : modoBiblioteca() ? nullptr : m_filtrosFoto;
        if (ui->stackVista->currentWidget() == ui->pageFiltro && m_comparando != propio)
            ui->stackVista->setCurrentWidget(ui->pageResultado);
        actualizarVista();
        actualizarControles();
    });
    connect(ui->comboVista, &QComboBox::currentIndexChanged, this, [this] {
        m_verPrevia = false;
        actualizarVista();
    });
    connect(ui->btnZoomMas, &QToolButton::clicked, this, [this] { m_vista->zoomIn(); });
    connect(ui->btnZoomMenos, &QToolButton::clicked, this, [this] { m_vista->zoomOut(); });
    connect(ui->btnZoomAjustar, &QToolButton::clicked, this, [this] { m_vista->fit(); });
    connect(ui->btnGuardarPng, &QPushButton::clicked, this, &MainWindow::guardarPng);
    connect(ui->actionGuardarPng, &QAction::triggered, this, &MainWindow::guardarPng);

    // filtros
    for (PanelFiltros *panel : {m_filtrosFoto, m_filtrosVideo}) {
        connect(panel, &PanelFiltros::cambiado, this, [this, panel](bool solo) { filtrosCambiados(panel, solo); });
        connect(panel, &PanelFiltros::compararPedido, this, [this, panel] { abrirComparacion(panel); });
        connect(panel, &PanelFiltros::quitadosTodos, this, [this, panel] {
            if (m_comparando == panel && ui->stackVista->currentWidget() == ui->pageFiltro) {
                ui->stackVista->setCurrentWidget(ui->pageResultado);
                actualizarVista();
            }
        });
    }
    connect(ui->sliderDivision, &QSlider::valueChanged, this, &MainWindow::actualizarComparacion);
    connect(ui->comboModoComparar, &QComboBox::currentIndexChanged, this, &MainWindow::cambiarModoComparar);
    connect(ui->btnVolverResultado, &QPushButton::clicked, this, [this] {
        ui->stackVista->setCurrentWidget(ui->pageResultado);
        actualizarVista();
    });
    connect(ui->stackVista, &QStackedWidget::currentChanged, this, [this] {
        if (ui->stackVista->currentWidget() == ui->pageFiltro) {
            m_vista->clear();
        } else {
            m_fuenteFiltro.release();
            m_filtrada.release();
            m_vistaFiltro->clear();
            m_comparando = nullptr;
        }
    });
    // arrastrar sobre la imagen tambien mueve la division
    ui->vistaFiltro->viewport()->installEventFilter(this);
    ui->vistaFiltro->viewport()->setCursor(Qt::SplitHCursor);

    // en el panel con scroll la rueda cambiaba valores sin querer: solo si tienen el foco
    for (QWidget *w : ui->tabModos->findChildren<QAbstractSpinBox *>())
        w->setFocusPolicy(Qt::StrongFocus), w->installEventFilter(this);
    for (QWidget *w : ui->tabModos->findChildren<QComboBox *>())
        w->setFocusPolicy(Qt::StrongFocus), w->installEventFilter(this);

    connect(ui->btnCancelar, &QPushButton::clicked, this, [this] {
        if (m_worker) {
            m_worker->cancel();
            ui->labelEtapa->setText(tr("Cancelando..."));
        }
    });

    actualizarTamResultado();
    actualizarTamVideo();
    actualizarControles();
}

MainWindow::~MainWindow()
{
    delete ui;
}

// carpetas de videos de ejecuciones que se cerraron mal (p. ej. al parar desde Qt Creator)
void MainWindow::limpiarTemporalesViejos()
{
    const QDir temp(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    const QDateTime ahora = QDateTime::currentDateTime();
    for (const QFileInfo &d : temp.entryInfoList({"Videomosaico_*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (d.absoluteFilePath() == QFileInfo(m_dirTrabajo).absoluteFilePath())
            continue;
        const QString candado = d.absoluteFilePath() + "/en_uso.lock";
        bool borrar;
        if (QFile::exists(candado)) {
            // si el proceso que lo puso ya no existe, qt lo da por abandonado y deja cogerlo
            QLockFile lock(candado);
            borrar = lock.tryLock(0);
            lock.unlock();
        } else {
            borrar = d.lastModified().secsTo(ahora) > 24 * 3600; // de versiones sin candado
        }
        if (borrar)
            QDir(d.absoluteFilePath()).removeRecursively();
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // no cerrar con el hilo trabajando
    if (m_worker && m_hilo) {
        m_worker->cancel();
        m_hilo->quit();
        m_hilo->wait();
    }
    cerrarResultadoVideo();
    m_capB.release();
    m_candado.reset();
    QDir(m_dirTrabajo).removeRecursively();
    event->accept();
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
    // rueda sobre un spin o desplegable sin foco: que se mueva el panel, no el valor
    if (event->type() == QEvent::Wheel && (qobject_cast<QAbstractSpinBox *>(obj) || qobject_cast<QComboBox *>(obj))) {
        auto *w = static_cast<QWidget *>(obj);
        if (!w->hasFocus() && w->parentWidget()) {
            QCoreApplication::sendEvent(w->parentWidget(), event);
            return true;
        }
    }
    // solo en antes/despues (en paso a paso no hay division)
    if (obj == ui->vistaFiltro->viewport() && !m_fuenteFiltro.empty() && ui->comboModoComparar->currentIndex() == 0) {
        const bool pulsar = event->type() == QEvent::MouseButtonPress;
        const bool mover = event->type() == QEvent::MouseMove;
        if (pulsar || mover) {
            const auto *raton = static_cast<QMouseEvent *>(event);
            if (raton->buttons() & Qt::LeftButton) {
                const QPointF p = ui->vistaFiltro->mapToScene(raton->position().toPoint());
                const double f = std::clamp(p.x() / m_fuenteFiltro.cols, 0.0, 1.0);
                ui->sliderDivision->setValue(static_cast<int>(std::lround(f * ui->sliderDivision->maximum())));
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(obj, event);
}

// ---------------------------------------------------------------- biblioteca

void MainWindow::elegirVideoA()
{
    if (m_worker)
        return;
    const QString fichero = QFileDialog::getOpenFileName(
        this, tr("Elegir vídeo A"), m_ultimaCarpeta,
        tr("Vídeos (*.mp4 *.avi *.mkv *.mov *.webm *.wmv *.m4v);;Todos los ficheros (*)"));
    if (fichero.isEmpty())
        return;
    m_ultimaCarpeta = QFileInfo(fichero).absolutePath();
    cargarVideoA(fichero);
}

void MainWindow::cargarVideoA(const QString &fichero)
{
    const VideoInfo info = probeVideo(aRuta(fichero));
    if (!info.ok) {
        QMessageBox::warning(this, tr("Vídeo A"), tr("No se puede abrir el vídeo A:\n%1").arg(fichero));
        return;
    }

    m_videoA = fichero;
    m_infoVideoA = info;
    ui->editVideoA->setText(QFileInfo(fichero).fileName());
    ui->editVideoA->setToolTip(fichero);
    ui->labelInfoVideoA->setText(tr("%1 × %2 · %3 FPS · %4")
                                     .arg(info.size.width)
                                     .arg(info.size.height)
                                     .arg(decimal(info.fps, 2))
                                     .arg(formatoTiempo(info.duration)));
    m_biblioteca.reset();
    actualizarListaBibliotecas();
    actualizarEstimacion();
}

void MainWindow::abrirCamara()
{
    if (m_worker)
        return;
    // se queda con las bibliotecas (la cache lo reconoce por la ruta)
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/grabaciones";
    QDir().mkpath(dir);
    const QString nombre = dir + QDateTime::currentDateTime().toString("/'camara_'yyyyMMdd_hhmmss'.avi'");

    CamaraDialog dlg(nombre, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    ui->tabModos->setCurrentWidget(ui->tabBiblioteca);
    cargarVideoA(dlg.video());
}

void MainWindow::actualizarListaBibliotecas(const QString &seleccionar)
{
    int fila = -1;
    {
        const QSignalBlocker bloqueo(ui->listBibliotecas);
        ui->listBibliotecas->clear();
        if (!m_videoA.isEmpty()) {
            for (const LibrarySummary &s : m_cache->list(aRuta(m_videoA))) {
                auto *item = new QListWidgetItem(resumen(s.params, s.count, s.version), ui->listBibliotecas);
                item->setData(Qt::UserRole, aTexto(s.dir));
                if (aTexto(s.dir) == seleccionar)
                    fila = ui->listBibliotecas->count() - 1;
            }
        }
    }
    // si no se pide ninguna usamos la primera
    if (fila < 0 && ui->listBibliotecas->count() > 0)
        fila = 0;
    if (fila >= 0)
        ui->listBibliotecas->setCurrentRow(fila);
    else
        seleccionarBiblioteca();
}

void MainWindow::seleccionarBiblioteca()
{
    QListWidgetItem *item = ui->listBibliotecas->currentItem();
    m_biblioteca.reset();
    m_hoja.release();
    if (item) {
        try {
            const fs::path dir = aRuta(item->data(Qt::UserRole).toString());
            m_biblioteca = std::make_shared<TileLibrary>(TileLibrary::load(dir));
            // ponemos los parametros con los que se creo (las antiguas no, para no volver a crear una igual)
            const ExtractionParams &p = m_biblioteca->info.params;
            if (m_biblioteca->info.version >= 2) {
                ui->spinTamTesela->setValue(p.tileSize);
                ui->checkTodasTeselas->setChecked(p.maxTiles <= 0);
                if (p.maxTiles > 0)
                    ui->spinMaxTeselas->setValue(p.maxTiles);
                ui->checkDuplicados->setChecked(p.dropDuplicates);
            }
        } catch (const std::exception &e) {
            QMessageBox::warning(this, tr("Biblioteca"), tr("No se puede cargar la biblioteca:\n%1").arg(QString::fromUtf8(e.what())));
        }
    }
    // por defecto se pinta con teselas del tamano de la biblioteca (lo mas nitido)
    if (m_biblioteca) {
        ui->spinTamCeldaFoto->setValue(m_biblioteca->tileSize());
        ui->spinTamCeldaVideo->setValue(m_biblioteca->tileSize());
        // FLANN solo compensa con bibliotecas grandes (medido: a partir de unas 10 000)
        const int busqueda = m_biblioteca->size() > kTeselasFlann ? 1 : 0;
        ui->comboBusquedaFoto->setCurrentIndex(busqueda);
        ui->comboBusquedaVideo->setCurrentIndex(busqueda);
    }
    actualizarTamResultado();
    actualizarTamVideo();
    if (modoBiblioteca())
        actualizarVista(); // la hoja de la nueva
    actualizarControles();
}

void MainWindow::crearBiblioteca()
{
    if (m_videoA.isEmpty() || m_worker)
        return;

    const ExtractionParams p = parametrosExtraccion();

    const fs::path video = aRuta(m_videoA);
    const fs::path dir = m_cache->libraryDir(video, p);
    if (fs::exists(dir / "library.yml")) {
        actualizarListaBibliotecas(aTexto(dir));
        statusBar()->showMessage(tr("Esa biblioteca ya existía, se ha seleccionado"), 5000);
        return;
    }

    // no hay tope: si va a necesitar mucha memoria solo se pregunta
    const ExtractionPlan plan = planExtraction(m_infoVideoA.size, m_infoVideoA.frames, m_infoVideoA.fps, p);
    if (plan.memoryMB > kMemoriaAviso) {
        const auto resp = QMessageBox::question(
            this, tr("Biblioteca muy grande"),
            tr("Crear esta biblioteca necesitará unos %1 MB de memoria y ocupará unos %2 MB en disco. "
               "Puede tardar bastante o fallar si el equipo tiene poca memoria.\n\n¿Crearla igualmente?")
                .arg(decimal(plan.memoryMB, 0))
                .arg(decimal(plan.diskMB, 0)));
        if (resp != QMessageBox::Yes)
            return;
    }

    const LibraryCache *cache = m_cache.get();
    auto salida = std::make_shared<fs::path>();
    lanzarTrabajo(
        tr("Creando biblioteca"),
        [=](Worker &w) {
            const ProgressFn progreso = [&w](int pct, const std::string &msg) { w.report(pct, QString::fromStdString(msg)); };
            const CancelFn cancelar = [&w] { return w.isCancelled(); };

            TileLibrary lib;
            lib.info.params = p; // extractTiles apunta cada cuanto ha muestreado
            LibraryCache::fillVideoInfo(video, lib.info);
            lib.tiles = extractTiles(video, lib.info.params, progreso, cancelar);
            if (lib.tiles.empty())
                throw std::runtime_error("No se ha podido sacar ninguna tesela del vídeo A");
            lib.computeDescriptors(progreso, cancelar);
            lib.computeStats();
            checkCancel(cancelar);
            w.report(100, QObject::tr("Guardando biblioteca..."));
            *salida = cache->store(video, lib);
        },
        [=] {
            actualizarListaBibliotecas(aTexto(*salida));
            statusBar()->showMessage(tr("Biblioteca creada"), 5000);
            if (m_biblioteca && m_biblioteca->size() < 30) {
                QMessageBox::information(
                    this, tr("Pocas teselas"),
                    tr("Solo se han sacado %1 del vídeo A, así que el mosaico repetirá mucho las mismas piezas.\n\n"
                       "Para sacar más: desmarca «Descartar teselas casi repetidas» "
                       "o usa un vídeo más largo y variado.").arg(nTeselas(m_biblioteca->size())));
            }
        });
}

ExtractionParams MainWindow::parametrosExtraccion() const
{
    ExtractionParams p;
    p.tileSize = ui->spinTamTesela->value();
    p.maxTiles = ui->checkTodasTeselas->isChecked() ? 0 : ui->spinMaxTeselas->value();
    p.dropDuplicates = ui->checkDuplicados->isChecked();
    return p;
}

// cuanto va a costar la biblioteca con este video (solo avisa, no limita)
void MainWindow::actualizarEstimacion()
{
    ui->spinMaxTeselas->setEnabled(!ui->checkTodasTeselas->isChecked());
    QString txt = tr("Se recorre todo el vídeo y se eligen las teselas más variadas.");
    bool aviso = false;
    if (m_infoVideoA.ok) {
        const ExtractionParams p = parametrosExtraccion();
        const ExtractionPlan plan = planExtraction(m_infoVideoA.size, m_infoVideoA.frames, m_infoVideoA.fps, p);
        const QString disco = plan.diskMB < 1.0 ? tr("<1") : decimal(plan.diskMB, 0);
        txt += tr("\nMirará ~%1 fotogramas · disco ~%2 MB · memoria ~%3 MB.")
                   .arg(QLocale().toString(plan.frames))
                   .arg(disco)
                   .arg(decimal(plan.memoryMB, 0));
        if (p.maxTiles > 0 && plan.maxFromVideo > 0 && p.maxTiles > plan.maxFromVideo)
            txt += tr("\nVídeo corto: saldrán menos (como mucho %1).").arg(QLocale().toString(plan.maxFromVideo));
        if (!plan.seek && m_infoVideoA.duration > 20 * 60)
            txt += tr("\nLeerá el vídeo entero: puede tardar unos minutos.");
        if (plan.memoryMB > kMemoriaAviso) {
            txt += tr("\nAviso: mucha memoria, puede ir lento o fallar con poca RAM.");
            aviso = true;
        }
    }
    ponerAviso(ui->labelAyudaExtraccion, txt, aviso);
}

void MainWindow::eliminarBiblioteca()
{
    QListWidgetItem *item = ui->listBibliotecas->currentItem();
    if (!item || m_worker)
        return;
    const auto resp = QMessageBox::question(this, tr("Eliminar biblioteca"),
                                            tr("¿Eliminar la biblioteca «%1»?").arg(item->text()));
    if (resp != QMessageBox::Yes)
        return;
    try {
        LibraryCache::remove(aRuta(item->data(Qt::UserRole).toString()));
    } catch (const std::exception &e) {
        QMessageBox::warning(this, tr("Eliminar biblioteca"), QString::fromUtf8(e.what()));
    }
    m_biblioteca.reset();
    actualizarListaBibliotecas();
}

void MainWindow::verTeselas()
{
    if (!m_biblioteca)
        return;
    reproducir(false);
    ui->tabModos->setCurrentWidget(ui->tabBiblioteca);
    ui->stackVista->setCurrentWidget(ui->pageResultado);
    actualizarVista();
    m_vista->fit();
    statusBar()->showMessage(tr("Hoja de teselas: %1").arg(nTeselas(m_biblioteca->size())), 5000);
}

// ---------------------------------------------------------------- fotomosaico

void MainWindow::elegirImagen()
{
    if (m_worker)
        return;
    const QString fichero = QFileDialog::getOpenFileName(
        this, tr("Elegir imagen objetivo"), m_ultimaCarpeta,
        tr("Imágenes (*.png *.jpg *.jpeg *.bmp *.tif *.tiff *.webp);;Todos los ficheros (*)"));
    if (fichero.isEmpty())
        return;
    m_ultimaCarpeta = QFileInfo(fichero).absolutePath();

    const cv::Mat img = readImage(aRuta(fichero));
    if (img.empty()) {
        QMessageBox::warning(this, tr("Imagen"), tr("No se puede abrir la imagen:\n%1").arg(fichero));
        return;
    }

    // imagen nueva: se pierde el mosaico (los filtros se quedan y se aplican a la nueva)
    m_imagen = img;
    m_mosaico.release();
    m_objetivo.release();
    recalcularResultado();
    actualizarTamResultado();
    ui->editImagen->setText(QFileInfo(fichero).fileName());
    ui->editImagen->setToolTip(fichero);
    ui->labelInfoImagen->setText(tr("%1 × %2 px").arg(img.cols).arg(img.rows));
    ui->tabModos->setCurrentWidget(ui->tabFotomosaico);
    ui->stackVista->setCurrentWidget(ui->pageResultado);
    {
        const QSignalBlocker bloqueo(ui->comboVista);
        ui->comboVista->setCurrentIndex(1); // original
    }
    actualizarVista();
    actualizarControles();
}

MosaicParams MainWindow::parametrosFoto() const
{
    MosaicParams p;
    p.alpha = ui->dspinAlfaFoto->value();
    p.avoidRepeats = ui->checkRepeticiones->isChecked();
    p.columns = ui->spinColumnasFoto->value();
    p.colorAdjust = ui->spinAjusteColorFoto->value() / 100.0;
    p.cellSize = ui->spinTamCeldaFoto->value();
    p.overlap = std::min(ui->spinSolapeFoto->value(), p.cellSize / 2);
    p.blend = static_cast<Blend>(ui->comboMezclaFoto->currentIndex());
    p.useFlann = ui->comboBusquedaFoto->currentIndex() == 1;
    return p;
}

// dice de que tamano saldra el mosaico con las columnas, el tamano de tesela y el solape elegidos
void MainWindow::actualizarTamResultado()
{
    bool aviso = false;
    const QString txt = textoTamano(parametrosFoto(), ui->spinSolapeFoto->value(), m_imagen.empty() ? cv::Size() : m_imagen.size(),
                                    m_biblioteca ? m_biblioteca->tileSize() : 0, false, aviso);
    ponerAviso(ui->labelTamResultadoFoto, txt, aviso);
}

void MainWindow::generarFotomosaico()
{
    if (!m_biblioteca || m_imagen.empty() || m_worker)
        return;

    const MosaicParams p = parametrosFoto();

    // tamano final: si es muy grande se avisa; solo se para si no se podria ni mostrar
    const cv::Size tam = mosaicSize(m_imagen.size(), p.columns, p.cellSize, p.overlap);
    const int lado = std::max(tam.width, tam.height);
    if (lado > kLadoMaximo) {
        QMessageBox::warning(this, tr("Fotomosaico"),
                             tr("La imagen saldría de %1 × %2 px y no se podría mostrar (máximo %3 px por lado). "
                                "Baja las teselas a lo ancho o el tamaño de cada tesela.")
                                 .arg(tam.width)
                                 .arg(tam.height)
                                 .arg(kLadoMaximo));
        return;
    }
    if (lado > kLadoAviso) {
        const auto resp = QMessageBox::question(
            this, tr("Fotomosaico"),
            tr("La imagen saldrá de %1 × %2 px (unos %3 MB en memoria) y puede ir lenta al verla.\n\n¿Generarla igualmente?")
                .arg(tam.width)
                .arg(tam.height)
                .arg(decimal(3.0 * tam.width * tam.height / (1024.0 * 1024.0), 0)));
        if (resp != QMessageBox::Yes)
            return;
    }

    const std::shared_ptr<TileLibrary> lib = m_biblioteca;
    const cv::Mat img = m_imagen;
    auto res = std::make_shared<MosaicResult>();
    auto ms = std::make_shared<qint64>(0);
    lanzarTrabajo(
        tr("Generando fotomosaico"),
        [=](Worker &w) {
            QElapsedTimer t;
            t.start();
            *res = buildMosaic(img, *lib, p,
                               [&w](int pct, const std::string &msg) { w.report(pct, QString::fromStdString(msg)); },
                               [&w] { return w.isCancelled(); });
            *ms = t.elapsed();
        },
        [=] {
            m_mosaico = res->image;
            m_objetivo = res->target;
            recalcularResultado(); // los filtros que haya se mantienen
            ui->stackVista->setCurrentWidget(ui->pageResultado);
            {
                const QSignalBlocker bloqueo(ui->comboVista);
                ui->comboVista->setCurrentIndex(0); // resultado
            }
            actualizarVista();
            statusBar()->showMessage(tr("Mosaico de %1 × %2 teselas (%3 × %4 px) en %5 s")
                                         .arg(res->cols)
                                         .arg(res->rows)
                                         .arg(res->image.cols)
                                         .arg(res->image.rows)
                                         .arg(decimal(*ms / 1000.0, 2)));
        });
}

const cv::Mat &MainWindow::baseFoto() const
{
    // los filtros siempre se aplican sobre esto (nunca encima del resultado ya filtrado)
    return !m_mosaico.empty() ? m_mosaico : m_imagen;
}

void MainWindow::recalcularResultado()
{
    const std::vector<FilterStep> pasos = m_filtrosFoto->pasos();
    if (pasos.empty() || baseFoto().empty())
        m_resultado = m_mosaico;
    else
        m_resultado = applyFilters(baseFoto(), pasos);
}

// ---------------------------------------------------------------- videomosaico

void MainWindow::elegirVideoB()
{
    if (m_worker)
        return;
    const QString fichero = QFileDialog::getOpenFileName(
        this, tr("Elegir vídeo B"), m_ultimaCarpeta,
        tr("Vídeos (*.mp4 *.avi *.mkv *.mov *.webm *.wmv *.m4v);;Todos los ficheros (*)"));
    if (fichero.isEmpty())
        return;
    m_ultimaCarpeta = QFileInfo(fichero).absolutePath();

    struct LoadedVideo {
        VideoInfo info;
        VideoView view;
        cv::VideoCapture capture;
        cv::Mat preview;
    };
    const auto loaded = std::make_shared<LoadedVideo>();
    lanzarTrabajo(tr("Abriendo vídeo B"), [fichero, loaded](Worker &w) {
        const auto cancel = [&w] { return w.isCancelled(); };
        loaded->info = probeVideo(aRuta(fichero));
        if (!loaded->info.ok || !std::isfinite(loaded->info.fps) || loaded->info.fps <= 0.0)
            throw std::runtime_error("No se puede abrir el vídeo B");
        loaded->view = videoView(aRuta(fichero), [&w](int pct, const std::string &msg) {
            w.report(pct * 9 / 10, QString::fromStdString(msg));
        }, cancel);
        checkCancel(cancel);
        w.report(95, tr("Leyendo la vista previa..."));
        cv::Mat frame;
        if (!loaded->capture.open(videoPathArg(aRuta(fichero)), cv::CAP_FFMPEG, {cv::CAP_PROP_N_THREADS, 2})
            || !loaded->capture.read(frame) || frame.empty())
            throw std::runtime_error("No se puede leer el primer fotograma del vídeo B");
        loaded->preview = viewFrame(frame, loaded->view).clone();
        checkCancel(cancel);
    }, [this, fichero, loaded] {
        const VideoInfo &info = loaded->info;
        // B nuevo: lo generado era del otro B y se quita (como al cambiar de imagen en Foto)
        cerrarResultadoVideo();
        m_resumenVideo = VideoResult();
        ponerAviso(ui->labelResumenVideo, QString(), false);
        m_verPrevia = false;
        m_videoB = fichero;
        m_infoVideoB = info;
        m_vistaB = loaded->view;
        m_capB = loaded->capture;
        m_previewB = loaded->preview;
        m_fotogramaB = 0;
        m_finPrevia = false;
        actualizarPosicionVideo(m_fotogramaB, info.frames, info.fps);
        ui->editVideoB->setText(QFileInfo(fichero).fileName());
        ui->editVideoB->setToolTip(fichero);
        QString txt = tr("%1 × %2 · %3 FPS · %4").arg(info.size.width).arg(info.size.height).arg(decimal(info.fps, 2)).arg(formatoTiempo(info.duration));
        const cv::Size visto = m_vistaB.size();
        if (visto != info.size) {
            QStringList por;
            if (m_vistaB.content.size() != info.size)
                por << tr("sin las bandas negras");
            if (m_vistaB.sarNum != m_vistaB.sarDen)
                por << tr("con los píxeles %1:%2 corregidos").arg(m_vistaB.sarNum).arg(m_vistaB.sarDen);
            txt += tr("\nSe usa como %1 × %2 (%3)").arg(visto.width).arg(visto.height).arg(por.join(tr(" y ")));
        }
        ponerAviso(ui->labelInfoVideoB, txt, false);
        {
            // el inicio no puede pasar del final (y con otro video se empieza desde 0)
            const QSignalBlocker bloqueo(ui->dspinInicio);
            ui->dspinInicio->setMaximum(std::max(0.0, info.duration - 0.1));
            ui->dspinInicio->setValue(0.0);
        }
        ui->tabModos->setCurrentWidget(ui->tabVideomosaico);
        ui->stackVista->setCurrentWidget(ui->pageResultado);
        {
            const QSignalBlocker bloqueo(ui->comboVista);
            ui->comboVista->setCurrentIndex(0);
        }
        actualizarTamVideo();
        actualizarControles();
    });
}

bool MainWindow::mostrarPreviaB(int i)
{
    if (!m_capB.isOpened() || i < 0 || (m_infoVideoB.frames > 0 && i >= m_infoVideoB.frames))
        return false;
    // se lee seguido hasta que el usuario mueve la barra o cambia el inicio
    if ((m_finPrevia || i != m_fotogramaB + 1) && !m_capB.set(cv::CAP_PROP_POS_FRAMES, i)) {
        m_finPrevia = true;
        return false;
    }
    cv::Mat frame;
    if (!m_capB.read(frame) || frame.empty()) {
        m_finPrevia = true;
        return false;
    }
    m_previewB = viewFrame(frame, m_vistaB);
    m_fotogramaB = i;
    m_finPrevia = false;
    m_verPrevia = true;
    if (!m_hayVideo)
        actualizarPosicionVideo(i, m_infoVideoB.frames, m_infoVideoB.fps);
    if (modoVideo() && ui->stackVista->currentWidget() == ui->pageResultado)
        actualizarVista();
    refrescarComparacionVideo();
    return true;
}

void MainWindow::inicioCambiado()
{
    if (m_worker || !m_capB.isOpened())
        return;
    reproducir(false);
    const int i = static_cast<int>(std::lround(ui->dspinInicio->value() * m_infoVideoB.fps));
    const int inicio = m_infoVideoB.frames > 0 ? std::min(i, m_infoVideoB.frames - 1) : i;
    if (mostrarPreviaB(inicio) && m_hayVideo) {
        statusBar()->showMessage(tr("Vista previa de B en %1 s. Pulsa ▶ o mueve la barra de tiempo para volver al videomosaico.")
                                     .arg(decimal(ui->dspinInicio->value())),
                                 8000);
    }
    actualizarControles();
}

bool MainWindow::viendoPrevia() const
{
    return !m_previewB.empty() && (!m_hayVideo || m_verPrevia);
}

// B donde empieza el fragmento, ya al tamano del video
cv::Mat MainWindow::previaB() const
{
    return fitTarget(m_previewB, videoMosaicSize(m_previewB.size(), parametrosVideo().mosaic, ui->spinTamCeldaVideo->value()));
}

// si se esta comparando el video, que siga a lo que se ve (otro fotograma o la vista previa)
void MainWindow::refrescarComparacionVideo()
{
    if (m_comparando != m_filtrosVideo || ui->stackVista->currentWidget() != ui->pageFiltro)
        return;
    if ((viendoPrevia() ? m_previewB : m_fotoMosaico).empty())
        return;
    actualizarFiltro();
}

// tamano de cada fotograma: el del fotomosaico de un fotograma de B
cv::Size MainWindow::tamVideo() const
{
    const VideoParams v = parametrosVideo();
    return videoMosaicSize(m_vistaB.size(), v.mosaic, v.mosaic.cellSize);
}

void MainWindow::actualizarTamVideo()
{
    bool aviso = false;
    const QString txt = textoTamano(parametrosVideo().mosaic, ui->spinSolapeVideo->value(),
                                    m_videoB.isEmpty() ? cv::Size() : m_vistaB.size(),
                                    m_biblioteca ? m_biblioteca->tileSize() : 0, true, aviso);
    ponerAviso(ui->labelTamResultadoVideo, txt, aviso);
    actualizarFragmento(); // lo que ocupa depende del tamano
    if (modoVideo() && viendoPrevia() && ui->stackVista->currentWidget() == ui->pageResultado)
        actualizarVista(); // la vista previa sale ya a ese tamano
}

// lo que va a salir con el fragmento elegido (solo avisa)
void MainWindow::actualizarFragmento()
{
    const VideoParams v = parametrosVideo();
    QString txt;
    bool aviso = false;
    if (m_videoB.isEmpty()) {
        txt = tr("Elige el vídeo B.");
    } else {
        const double fps = std::min(v.fps, m_infoVideoB.fps);
        const int n = static_cast<int>(sampleFrames(m_infoVideoB.fps, m_infoVideoB.frames, v.start, v.duration, fps).size());
        // MJPG de un mosaico ~0,3 bytes por pixel y el objetivo algo menos
        const cv::Size tam = tamVideo();
        const double mb = n * 0.4 * tam.width * tam.height / (1024.0 * 1024.0);
        txt = tr("Saldrán %1 fotogramas (unos %2 MB en la carpeta temporal).").arg(n).arg(decimal(std::max(1.0, mb), 0));
        if (n == 0) {
            txt = tr("El inicio está después del final de B (dura %1 s).").arg(decimal(m_infoVideoB.duration));
            aviso = true;
        } else if (m_infoVideoB.duration > 0.0 && v.start + v.duration > m_infoVideoB.duration + 1e-6) {
            txt += tr("\nB acaba antes: el fragmento se queda en %1 s.").arg(decimal(m_infoVideoB.duration - v.start));
            aviso = true;
        }
        if (v.fps > m_infoVideoB.fps + 1e-6) {
            txt += tr("\nB tiene %1 FPS: se usarán esos (no se inventan fotogramas).").arg(decimal(m_infoVideoB.fps, 2));
            aviso = true;
        }
    }
    if (v.duration > kFragmentoLargo) {
        txt += tr("\nFragmento largo: tardará más en generarse.");
        aviso = true;
    }
    ponerAviso(ui->labelInfoFragmento, txt, aviso);
}

VideoParams MainWindow::parametrosVideo() const
{
    VideoParams v;
    v.start = ui->dspinInicio->value();
    v.duration = ui->dspinDuracion->value();
    v.fps = ui->spinFps->value();
    // los mismos parametros que el fotomosaico
    v.mosaic.alpha = ui->dspinAlfaVideo->value();
    v.mosaic.avoidRepeats = ui->checkRepeticionesVideo->isChecked();
    v.mosaic.columns = ui->spinColumnasVideo->value();
    v.mosaic.colorAdjust = ui->spinAjusteColorVideo->value() / 100.0;
    v.mosaic.cellSize = ui->spinTamCeldaVideo->value();
    v.mosaic.overlap = std::min(ui->spinSolapeVideo->value(), v.mosaic.cellSize / 2);
    v.mosaic.blend = static_cast<Blend>(ui->comboMezclaVideo->currentIndex());
    v.mosaic.useFlann = ui->comboBusquedaVideo->currentIndex() == 1;
    v.temporal = ui->groupTemporal->isChecked();
    v.lambda = ui->dspinLambda->value();
    v.resetOnCuts = ui->checkCortes->isChecked();
    return v;
}

void MainWindow::copiarAjustesFoto()
{
    const QSignalBlocker bloqueo(ui->comboMezclaVideo);
    ui->dspinAlfaVideo->setValue(ui->dspinAlfaFoto->value());
    ui->spinSolapeVideo->setValue(ui->spinSolapeFoto->value());
    ui->comboMezclaVideo->setCurrentIndex(ui->comboMezclaFoto->currentIndex());
    ui->spinColumnasVideo->setValue(ui->spinColumnasFoto->value());
    ui->spinTamCeldaVideo->setValue(ui->spinTamCeldaFoto->value());
    ui->spinAjusteColorVideo->setValue(ui->spinAjusteColorFoto->value());
    ui->comboBusquedaVideo->setCurrentIndex(ui->comboBusquedaFoto->currentIndex());
    ui->checkRepeticionesVideo->setChecked(ui->checkRepeticiones->isChecked());
    actualizarTamVideo();
    statusBar()->showMessage(tr("Ajustes del mosaico copiados de la pestaña Foto"), 4000);
}

void MainWindow::generarVideo()
{
    if (!m_biblioteca || m_videoB.isEmpty() || m_worker)
        return;
    const VideoParams v = parametrosVideo();
    const cv::Size tam = tamVideo();
    const int lado = std::max(tam.width, tam.height);
    if (lado > kLadoMaximo) {
        QMessageBox::warning(this, tr("Videomosaico"),
                             tr("Cada fotograma saldría de %1 × %2 px y no se podría mostrar (máximo %3 px por lado). "
                                "Baja las teselas a lo ancho o el tamaño de cada tesela.")
                                 .arg(tam.width)
                                 .arg(tam.height)
                                 .arg(kLadoMaximo));
        return;
    }
    if (lado > kLadoAviso) {
        const auto resp = QMessageBox::question(this, tr("Videomosaico"),
                                                tr("Cada fotograma saldrá de %1 × %2 px: tardará bastante y el vídeo ocupará mucho.\n\n"
                                                   "¿Generarlo igualmente?")
                                                    .arg(tam.width)
                                                    .arg(tam.height));
        if (resp != QMessageBox::Yes)
            return;
    }
    if (!m_candado) {
        QDir().mkpath(m_dirTrabajo);
        m_candado = std::make_unique<QLockFile>(m_dirTrabajo + "/en_uso.lock");
        m_candado->tryLock(0);
    }
    // cada vez con otro nombre: el resultado anterior sigue abierto hasta que acabe este
    ++m_numGenerado;
    const QString mosaico = m_dirTrabajo + QString("/mosaico_%1.avi").arg(m_numGenerado);
    const QString objetivo = m_dirTrabajo + QString("/objetivo_%1.avi").arg(m_numGenerado);

    const std::shared_ptr<TileLibrary> lib = m_biblioteca;
    const fs::path videoB = aRuta(m_videoB), outM = aRuta(mosaico), outT = aRuta(objetivo);
    auto res = std::make_shared<VideoResult>();
    auto ms = std::make_shared<qint64>(0);
    lanzarTrabajo(
        tr("Generando videomosaico"),
        [=](Worker &w) {
            QElapsedTimer t;
            t.start();
            *res = buildVideoMosaic(videoB, *lib, v, outM, outT,
                                    [&w](int pct, const std::string &msg) { w.report(pct, QString::fromStdString(msg)); },
                                    [&w] { return w.isCancelled(); });
            *ms = t.elapsed();
        },
        [=] {
            m_resumenVideo = *res;
            cerrarResultadoVideo();
            abrirResultadoVideo(mosaico, objetivo);
            const VideoResult &r = m_resumenVideo;
            QString txt = tr("%1 fotogramas de %2 × %3 px a %4 FPS (%5 × %6 teselas), de %7 s a %8 s de B.\n"
                             "%9 ms por fotograma · cambian el %10 % de las teselas entre fotogramas · distancia media %11")
                              .arg(r.frames.size())
                              .arg(r.size.width)
                              .arg(r.size.height)
                              .arg(decimal(r.fps, 2))
                              .arg(r.cols)
                              .arg(r.rows)
                              .arg(decimal(r.firstTime))
                              .arg(decimal(r.lastTime))
                              .arg(decimal(r.msPerFrame, 0))
                              .arg(decimal(r.changedMean))
                              .arg(decimal(r.distanceMean, 3));
            if (r.cuts > 0) {
                QStringList donde;
                for (size_t i = 0; i < r.frames.size(); ++i)
                    if (r.frames[i].cut)
                        donde << QString::number(i);
                txt += r.cuts == 1 ? tr("\n1 corte de escena (fotograma %1)").arg(donde.join(", "))
                                   : tr("\n%1 cortes de escena (fotogramas %2)").arg(r.cuts).arg(donde.join(", "));
            }
            ponerAviso(ui->labelResumenVideo, txt, false);
            statusBar()->showMessage(tr("Videomosaico generado en %1 s").arg(decimal(*ms / 1000.0, 1)), 8000);
        });
}

void MainWindow::abrirResultadoVideo(const QString &mosaico, const QString &objetivo)
{
    m_capMosaico.open(videoPathArg(aRuta(mosaico)), cv::CAP_FFMPEG);
    m_capObjetivo.open(videoPathArg(aRuta(objetivo)), cv::CAP_FFMPEG);
    if (!m_capMosaico.isOpened() || !m_capObjetivo.isOpened()) {
        QMessageBox::warning(this, tr("Videomosaico"), tr("No se puede abrir el vídeo generado."));
        cerrarResultadoVideo();
        return;
    }
    m_videoMosaico = mosaico;
    m_videoObjetivo = objetivo;
    m_numFotogramas = static_cast<int>(m_capMosaico.get(cv::CAP_PROP_FRAME_COUNT));
    m_hayVideo = m_numFotogramas > 0;
    m_fotograma = -1;
    ui->tabModos->setCurrentWidget(ui->tabVideomosaico);
    ui->stackVista->setCurrentWidget(ui->pageResultado);
    {
        const QSignalBlocker bloqueo(ui->comboVista);
        ui->comboVista->setCurrentIndex(0);
    }
    mostrarFotograma(0);
    actualizarControles();
}

void MainWindow::cerrarResultadoVideo()
{
    reproducir(false);
    m_capMosaico.release();
    m_capObjetivo.release();
    if (!m_videoMosaico.isEmpty())
        QFile::remove(m_videoMosaico);
    if (!m_videoObjetivo.isEmpty())
        QFile::remove(m_videoObjetivo);
    m_videoMosaico.clear();
    m_videoObjetivo.clear();
    m_hayVideo = false;
    m_numFotogramas = 0;
    m_fotograma = -1;
    m_fotoMosaico.release();
    m_fotoObjetivo.release();
    actualizarPosicionVideo(m_fotogramaB, m_infoVideoB.frames, m_infoVideoB.fps);
}

bool MainWindow::mostrarFotograma(int i)
{
    if (!m_hayVideo || i < 0 || i >= m_numFotogramas)
        return false;
    // seguido se lee en orden; si no, se salta (MJPG salta exacto)
    if (i != m_fotograma + 1) {
        m_capMosaico.set(cv::CAP_PROP_POS_FRAMES, i);
        m_capObjetivo.set(cv::CAP_PROP_POS_FRAMES, i);
    }
    cv::Mat a, b;
    if (!m_capMosaico.read(a) || !m_capObjetivo.read(b))
        return false;
    m_fotoMosaico = a;
    m_fotoObjetivo = b;
    m_fotograma = i;
    m_verPrevia = false;
    actualizarPosicionVideo(i, m_numFotogramas, m_resumenVideo.fps);
    if (modoVideo() && ui->stackVista->currentWidget() == ui->pageResultado)
        actualizarVista();
    refrescarComparacionVideo();
    return true;
}

void MainWindow::actualizarPosicionVideo(int i, int total, double fps)
{
    const QSignalBlocker bloqueo(ui->sliderTiempo);
    ui->sliderTiempo->setRange(0, std::max(0, total - 1));
    ui->sliderTiempo->setValue(i);
    const double frecuencia = fps > 0.0 ? fps : 10.0;
    const QString tiempo = formatoTiempo(std::max(0, i) / frecuencia);
    if (i < 0)
        ui->labelTiempo->setText(QStringLiteral("00:00 / 00:00"));
    else if (total <= 0)
        ui->labelTiempo->setText(tr("%1 · fotograma %2").arg(tiempo).arg(i + 1));
    else
        ui->labelTiempo->setText(tr("%1 / %2 · fotograma %3/%4")
                                     .arg(tiempo, formatoTiempo(total / frecuencia)).arg(i + 1).arg(total));
}

void MainWindow::reproducir(bool si)
{
    if (!si || m_worker || !modoVideo() || (!m_hayVideo && !m_capB.isOpened())) {
        m_timer->stop();
        ui->btnPlay->setText(QStringLiteral("▶"));
        return;
    }
    const bool previa = !m_hayVideo;
    if (previa) {
        if ((m_finPrevia || (m_infoVideoB.frames > 0 && m_fotogramaB + 1 >= m_infoVideoB.frames)) && !mostrarPreviaB(0))
            return;
    } else {
        if (m_fotograma + 1 >= m_numFotogramas && !mostrarFotograma(0))
            return;
        m_verPrevia = false;
    }
    ui->stackVista->setCurrentWidget(ui->pageResultado);
    actualizarVista();
    const double fps = previa ? m_infoVideoB.fps : m_resumenVideo.fps;
    m_timer->start(static_cast<int>(std::lround(std::clamp(1000.0 / (fps > 0.0 ? fps : 10.0), 1.0, 60000.0))));
    ui->btnPlay->setText(QStringLiteral("⏸"));
}

void MainWindow::exportarVideo()
{
    if (!m_hayVideo || m_worker)
        return;
    reproducir(false);
    QString filtro;
    QString fichero = QFileDialog::getSaveFileName(this, tr("Exportar vídeo"), m_ultimaCarpeta + "/videomosaico.avi",
                                                   tr("AVI (MJPG) (*.avi);;MP4 (*.mp4)"), &filtro);
    if (fichero.isEmpty())
        return;
    if (!fichero.endsWith(".avi", Qt::CaseInsensitive) && !fichero.endsWith(".mp4", Qt::CaseInsensitive))
        fichero += filtro.contains("mp4") ? ".mp4" : ".avi";
    m_ultimaCarpeta = QFileInfo(fichero).absolutePath();

    const fs::path in = aRuta(m_videoMosaico), out = aRuta(fichero);
    const std::vector<FilterStep> pasos = m_filtrosVideo->pasos();
    lanzarTrabajo(
        tr("Exportando vídeo"),
        [=](Worker &w) {
            exportVideo(in, out, pasos, [&w](int pct, const std::string &msg) { w.report(pct, QString::fromStdString(msg)); },
                        [&w] { return w.isCancelled(); });
        },
        [=] {
            statusBar()->showMessage(pasos.empty() ? tr("Vídeo exportado en %1").arg(fichero)
                                                   : tr("Vídeo exportado con los filtros en %1").arg(fichero),
                                     8000);
        });
}

// ---------------------------------------------------------------- vista

bool MainWindow::modoVideo() const
{
    return ui->tabModos->currentWidget() == ui->tabVideomosaico;
}

bool MainWindow::modoBiblioteca() const
{
    return ui->tabModos->currentWidget() == ui->tabBiblioteca;
}

const cv::Mat &MainWindow::hojaTeselas()
{
    if (m_hoja.empty() && m_biblioteca)
        m_hoja = m_biblioteca->atlas();
    return m_hoja;
}

void MainWindow::actualizarVista()
{
    cv::Mat mostrar;
    const int modo = ui->comboVista->currentIndex(); // 0 resultado, 1 original, 2 lado a lado
    if (modoBiblioteca()) {
        if (m_biblioteca)
            mostrar = hojaTeselas();
    } else if (modoVideo()) {
        // lo generado, o B donde empieza el fragmento (antes de generar o al mover el inicio)
        const bool previa = viendoPrevia();
        const cv::Mat base = previa ? previaB() : m_fotoMosaico;
        const cv::Mat original = previa ? base : m_fotoObjetivo;
        if (!base.empty()) {
            // los filtros del video se aplican al vuelo, no estan en el fichero
            const std::vector<FilterStep> pasos = m_filtrosVideo->pasos();
            const cv::Mat res = pasos.empty() ? base : applyFilters(base, pasos);
            if (modo == 0)
                mostrar = res;
            else if (modo == 1 || (previa && pasos.empty()) || original.size() != res.size())
                mostrar = original;
            else
                cv::hconcat(original, res, mostrar);
        }
    } else {
        // a la izquierda del lado a lado va lo que se ha usado como base
        const cv::Mat &izquierda = !m_mosaico.empty() ? m_objetivo : m_imagen;
        if (modo == 0)
            mostrar = !m_resultado.empty() ? m_resultado : m_imagen;
        else if (modo == 1)
            mostrar = m_imagen;
        else if (!m_resultado.empty() && izquierda.size() == m_resultado.size())
            cv::hconcat(izquierda, m_resultado, mostrar);
        else
            mostrar = m_imagen;
    }
    if (mostrar.empty())
        m_vista->clear();
    else
        m_vista->setImage(mostrar);
}

void MainWindow::guardarPng()
{
    cv::Mat img;
    QString nombre = "mosaico.png";
    if (modoBiblioteca()) {
        if (!m_biblioteca)
            return;
        img = hojaTeselas();
        nombre = "hoja_de_teselas.png";
    } else if (modoVideo()) {
        if (!m_hayVideo || m_fotoMosaico.empty())
            return;
        reproducir(false);
        if (m_verPrevia) {
            // se guarda el fotograma generado: que se vea lo que se guarda
            m_verPrevia = false;
            actualizarVista();
        }
        const std::vector<FilterStep> pasos = m_filtrosVideo->pasos();
        img = pasos.empty() ? m_fotoMosaico : applyFilters(m_fotoMosaico, pasos);
        nombre = QString("fotograma_%1.png").arg(m_fotograma + 1);
    } else {
        img = m_resultado;
    }
    if (img.empty())
        return;
    QString fichero = QFileDialog::getSaveFileName(this, tr("Guardar imagen"), m_ultimaCarpeta + "/" + nombre, tr("PNG (*.png)"));
    if (fichero.isEmpty())
        return;
    if (!fichero.endsWith(".png", Qt::CaseInsensitive))
        fichero += ".png";
    if (!writeImage(aRuta(fichero), img))
        QMessageBox::warning(this, tr("Guardar imagen"), tr("No se ha podido guardar:\n%1").arg(fichero));
    else
        statusBar()->showMessage(tr("Guardado en %1").arg(fichero), 5000);
}

// ---------------------------------------------------------------- filtros

void MainWindow::filtrosCambiados(PanelFiltros *panel, bool soloVistaPrevia)
{
    // los parametros se aplican al confirmar sus ajustes
    if (!soloVistaPrevia) {
        if (panel == m_filtrosFoto && !(panel == m_comparando && ui->stackVista->currentWidget() == ui->pageFiltro))
            recalcularResultado();
        const bool suPestana = (panel == m_filtrosVideo) == modoVideo();
        if (suPestana && ui->stackVista->currentWidget() == ui->pageResultado) {
            const bool hayAlgo = panel == m_filtrosFoto ? !m_resultado.empty() : (m_hayVideo || !m_previewB.empty());
            if (hayAlgo) {
                const QSignalBlocker bloqueo(ui->comboVista);
                ui->comboVista->setCurrentIndex(0); // para que se vea el filtro
            }
            actualizarVista();
        }
    }
    if (panel == m_comparando)
        actualizarFiltro(false);
    actualizarControles();
}

void MainWindow::abrirComparacion(PanelFiltros *panel)
{
    cv::Mat base;
    if (panel == m_filtrosVideo) {
        reproducir(false);
        base = viendoPrevia() ? previaB() : m_fotoMosaico; // lo que se esta viendo
    } else {
        base = baseFoto();
    }
    if (base.empty())
        return;
    m_comparando = panel;
    // empieza enseñando la original entera, los filtros aparecen al mover la barra
    {
        const QSignalBlocker bloqueo(ui->sliderDivision);
        ui->sliderDivision->setValue(0);
    }
    m_vistaFiltro->fit();
    ui->stackVista->setCurrentWidget(ui->pageFiltro);
    cambiarModoComparar();
}

void MainWindow::cambiarModoComparar()
{
    const bool division = ui->comboModoComparar->currentIndex() == 0;
    ui->labelLadoFiltro->setVisible(division);
    ui->sliderDivision->setVisible(division);
    ui->labelLadoOriginal->setVisible(division);
    ui->vistaFiltro->viewport()->setCursor(division ? Qt::SplitHCursor : Qt::ArrowCursor);
    actualizarFiltro();
}

void MainWindow::actualizarFiltro(bool reutilizarResultado)
{
    if (!m_comparando || ui->stackVista->currentWidget() != ui->pageFiltro)
        return;
    const bool foto = m_comparando == m_filtrosFoto;
    const cv::Mat base = foto ? baseFoto() : viendoPrevia() ? previaB() : m_fotoMosaico;
    if (base.empty()) return;
    const std::vector<FilterStep> pasos = m_comparando->pasos();
    const bool bandas = ui->comboModoComparar->currentIndex() != 0;
    if (foto && !reutilizarResultado) m_resultado.release();
    m_fuenteFiltro.release();
    m_filtrada.release();
    auto comparacion = compareFilters(base, pasos, bandas, 2400, foto ? m_resultado : cv::Mat());
    if (foto) m_resultado = pasos.empty() ? m_mosaico : comparacion.fullResult;
    m_fuenteFiltro = comparacion.before;
    m_filtrada = comparacion.after;
    m_histogramas->setHistograms(comparacion.beforeHistogram, comparacion.afterHistogram, comparacion.pixels);
    if (!bandas) {
        ui->labelTituloFiltro->setText(pasos.empty() ? tr("No hay filtros activos")
                                                     : tr("Antes / después: arrastra sobre la imagen o mueve la barra"));
        actualizarComparacion();
        return;
    }

    m_vistaFiltro->setImage(comparacion.bands);
    const double ancho = static_cast<double>(m_fuenteFiltro.cols) / (pasos.size() + 1);
    std::vector<BandLabel> etiquetas{{0.0, ancho, tr("Original"), tr("Orig."), QColor(150, 150, 150)}};
    int k = 0;
    for (const PanelFiltros::Info &f : m_comparando->activos()) {
        ++k;
        etiquetas.push_back({k * ancho, (k + 1) * ancho, QString("+ %1. %2").arg(f.numero).arg(f.nombre),
                             QString::number(f.numero), f.color});
    }
    m_vistaFiltro->setBandLabels(etiquetas);
    ui->labelTituloFiltro->setText(pasos.empty() ? tr("No hay filtros activos")
                                                 : tr("Paso a paso: cada franja añade el filtro de su color"));
}

void MainWindow::actualizarComparacion()
{
    if (ui->comboModoComparar->currentIndex() != 0 || m_filtrada.empty() || m_filtrada.size() != m_fuenteFiltro.size())
        return;
    const double f = static_cast<double>(ui->sliderDivision->value()) / ui->sliderDivision->maximum();
    m_vistaFiltro->setImage(splitCompare(m_filtrada, m_fuenteFiltro, f));
    const double x = f * m_fuenteFiltro.cols;
    m_vistaFiltro->setBandLabels({{0.0, x, tr("Con filtros"), QString(), QColor(224, 160, 48)},
                                  {x, static_cast<double>(m_fuenteFiltro.cols), tr("Original"), QString(),
                                   QColor(150, 150, 150)}});
}

// ---------------------------------------------------------------- hilo de trabajo

void MainWindow::lanzarTrabajo(const QString &titulo, Worker::Job trabajo, std::function<void()> alTerminar)
{
    reproducir(false);
    auto *hilo = new QThread(this);
    auto *worker = new Worker(std::move(trabajo));
    worker->moveToThread(hilo);

    connect(hilo, &QThread::started, worker, &Worker::run);
    connect(worker, &Worker::progress, this, [this](int pct, const QString &msg) {
        ui->progressBar->setValue(pct);
        ui->labelEtapa->setText(msg);
    });
    connect(worker, &Worker::finished, this, [this, alTerminar] {
        ui->progressBar->setValue(100);
        ui->labelEtapa->setText(tr("Listo"));
        alTerminar();
    });
    connect(worker, &Worker::cancelled, this, [this] {
        ui->progressBar->setValue(0);
        ui->labelEtapa->setText(tr("Cancelado"));
    });
    connect(worker, &Worker::failed, this, [this, titulo](const QString &error) {
        ui->progressBar->setValue(0);
        ui->labelEtapa->setText(tr("Error"));
        QMessageBox::warning(this, titulo, error);
    });

    // acabe como acabe, se para el hilo y se limpia
    connect(worker, &Worker::finished, hilo, &QThread::quit);
    connect(worker, &Worker::cancelled, hilo, &QThread::quit);
    connect(worker, &Worker::failed, hilo, &QThread::quit);
    connect(hilo, &QThread::finished, worker, &QObject::deleteLater);
    connect(hilo, &QThread::finished, hilo, &QObject::deleteLater);
    connect(hilo, &QThread::finished, this, [this] {
        m_worker = nullptr;
        m_hilo = nullptr;
        actualizarControles();
    });

    m_worker = worker;
    m_hilo = hilo;
    ui->progressBar->setValue(0);
    ui->labelEtapa->setText(titulo + "...");
    actualizarControles();
    hilo->start();
}

void MainWindow::actualizarControles()
{
    const bool libre = m_worker == nullptr;
    const bool hayVideoA = !m_videoA.isEmpty();
    const bool hayBiblioteca = m_biblioteca != nullptr;
    const bool hayImagen = !m_imagen.empty();
    const bool hayB = !m_videoB.isEmpty();

    // biblioteca
    ui->btnVideoA->setEnabled(libre);
    ui->actionAbrirVideoA->setEnabled(libre);
    ui->btnCamaraA->setEnabled(libre);
    ui->actionCamara->setEnabled(libre);
    ui->listBibliotecas->setEnabled(libre && hayVideoA);
    ui->btnEliminarBiblioteca->setEnabled(libre && ui->listBibliotecas->currentItem() != nullptr);
    ui->groupExtraccion->setEnabled(libre && hayVideoA);
    ui->btnVerTeselas->setEnabled(hayBiblioteca);
    if (hayBiblioteca) {
        const LibraryInfo &info = m_biblioteca->info;
        const QString teselas = tr("%1 de %2 px").arg(nTeselas(m_biblioteca->size())).arg(info.params.tileSize);
        ui->labelEstadoBiblioteca->setText(
            info.version < 2 ? tr("%1\nVersión antigua: solo tiene teselas del principio del vídeo. "
                                  "Crea una nueva para aprovechar todo el vídeo.").arg(teselas)
                             : tr("%1, sacadas de todo el vídeo").arg(teselas));
    } else {
        ui->labelEstadoBiblioteca->setText(hayVideoA ? tr("Sin biblioteca: crea una o elige una de la lista")
                                                     : tr("Sin biblioteca: elige primero el vídeo A"));
    }
    ajustarAlto(ui->labelEstadoBiblioteca);

    // fotomosaico
    ui->btnImagen->setEnabled(libre);
    ui->actionAbrirImagen->setEnabled(libre);
    ui->groupParamFoto->setEnabled(libre);
    ui->btnGenerarFoto->setEnabled(libre && hayBiblioteca && hayImagen);
    ui->btnGenerarFoto->setToolTip(!hayBiblioteca ? tr("Falta crear o elegir una biblioteca en la pestaña Biblioteca")
                                   : !hayImagen   ? tr("Falta elegir la imagen objetivo")
                                                  : QString());
    m_filtrosFoto->setHabilitado(libre, hayImagen);

    // videomosaico
    ui->btnVideoB->setEnabled(libre);
    ui->actionAbrirVideoB->setEnabled(libre);
    ui->groupParamVideo->setEnabled(libre);
    ui->btnGenerarVideo->setEnabled(libre && hayBiblioteca && hayB);
    ui->btnGenerarVideo->setToolTip(!hayBiblioteca ? tr("Falta crear o elegir una biblioteca en la pestaña Biblioteca")
                                    : !hayB        ? tr("Falta elegir el vídeo B")
                                                   : QString());
    m_filtrosVideo->setHabilitado(libre, m_hayVideo || !m_previewB.empty());

    // reproduccion y guardar (dependen de la pestaña)
    const bool video = modoVideo();
    ui->dspinInicio->setEnabled(libre);
    ui->btnPlay->setEnabled(libre && video && (m_hayVideo || m_capB.isOpened()));
    ui->sliderTiempo->setEnabled(libre && video && (m_hayVideo ? m_numFotogramas : m_infoVideoB.frames) > 1);
    // la barra de reproduccion y exportar solo tienen sentido en Video
    for (QWidget *w : {static_cast<QWidget *>(ui->btnPlay), static_cast<QWidget *>(ui->sliderTiempo),
                       static_cast<QWidget *>(ui->labelTiempo), static_cast<QWidget *>(ui->btnExportarVideo)})
        w->setVisible(video);
    ui->btnExportarVideo->setEnabled(libre && m_hayVideo);
    ui->actionExportarVideo->setEnabled(libre && m_hayVideo);
    // guardar lo que se ve en cada pestaña
    const bool biblio = modoBiblioteca();
    const bool guardar = libre && (video ? m_hayVideo : biblio ? hayBiblioteca : !m_resultado.empty());
    const QString textoGuardar = video ? tr("Guardar fotograma...") : biblio ? tr("Guardar hoja de teselas...") : tr("Guardar imagen...");
    ui->btnGuardarPng->setText(textoGuardar);
    ui->btnGuardarPng->setEnabled(guardar);
    ui->actionGuardarPng->setText("&" + textoGuardar);
    ui->actionGuardarPng->setEnabled(guardar);
    ui->comboVista->setEnabled(!biblio); // en la biblioteca solo hay hoja

    ui->btnCancelar->setEnabled(!libre);
}
