#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "core/Filters.h"
#include "core/ImageIO.h"
#include "core/LibraryCache.h"
#include "core/TileExtractor.h"
#include "core/TileLibrary.h"
#include "ui/CamaraDialog.h"
#include "ui/HistogramPanel.h"
#include "ui/ImageView.h"
#include "ui/PanelFiltros.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QListWidgetItem>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QToolButton>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <memory>

namespace {

constexpr int kLadoAviso = 8192;     // px: mas grande se pregunta antes de generar
constexpr int kLadoMaximo = 16384;   // px: mas grande no se puede mostrar
constexpr int kTeselasFlann = 10000; // con mas teselas se busca con FLANN por defecto

std::filesystem::path ruta(const QString &s)
{
    return std::filesystem::path(s.toStdWString());
}

QString decimal(double v, int d = 1)
{
    return QLocale().toString(v, 'f', d);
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

QString textoTamano(const MosaicParams &p, int solapePedido, cv::Size origen, int teselaBib, bool &aviso)
{
    QString txt;
    cv::Size tam(p.cellSize + (p.columns - 1) * (p.cellSize - p.overlap), 0);
    if (origen.empty()) {
        txt = QObject::tr("Cada fila tendrá %1 teselas de %2 px (%3 px de ancho)").arg(p.columns).arg(p.cellSize).arg(tam.width);
    } else {
        tam = mosaicSize(origen, p.columns, p.cellSize, p.overlap);
        const int cols = static_cast<int>(gridPositions(tam.width, p.cellSize, p.overlap).size());
        const int filas = static_cast<int>(gridPositions(tam.height, p.cellSize, p.overlap).size());
        txt = QObject::tr("Resultado: %1 × %2 teselas de %3 px = %4 × %5 px")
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
        txt += QObject::tr("\nEs una imagen muy grande: tardará más y ocupará mucha memoria.");
        aviso = true;
    }
    return txt;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    setWindowTitle(tr("Videomosaico"));

    m_vista = new ImageView(ui->vistaPrincipal);
    m_vistaFiltro = new ImageView(ui->vistaFiltro);
    m_histogramas = new HistogramPanel(ui->pageFiltro);
    ui->layoutPageFiltro->addWidget(m_histogramas);
    m_filtrosFoto = new PanelFiltros({ui->groupFiltrosFoto, ui->comboFiltroFoto, ui->btnAnadirFiltroFoto, ui->labelSinFiltrosFoto,
                                      ui->listFiltrosFoto, ui->btnCompararFiltroFoto, ui->btnQuitarFiltroFoto},
                                     this);
    ui->tabModos->setCurrentWidget(ui->tabBiblioteca);
    ui->stackVista->setCurrentWidget(ui->pageResultado);

    // se puede deslizar, pero los controles siguen bloqueados
    ui->contenidoVideomosaico->setEnabled(false);
    ui->tabModos->setTabToolTip(1, tr("Disponible en una etapa posterior"));

    ui->btnEliminarBiblioteca->setEnabled(false);
    ui->btnVerTeselas->setEnabled(false);
    ui->groupExtraccion->setEnabled(false);
    ui->btnCrearBiblioteca->setEnabled(false);
    ui->comboVista->setEnabled(false);
    ui->btnZoomMas->setEnabled(false);
    ui->btnZoomMenos->setEnabled(false);
    ui->btnPlay->setEnabled(false);
    ui->sliderTiempo->setEnabled(false);
    ui->btnGuardarPng->setEnabled(false);
    ui->btnGuardarPng->setText(tr("Guardar imagen..."));
    ui->btnExportarVideo->setEnabled(false);
    ui->progressBar->setEnabled(false);
    ui->btnCancelar->setEnabled(false);
    ui->actionAbrirVideoB->setEnabled(false);
    ui->actionExportarVideo->setEnabled(false);

    connect(ui->btnVideoA, &QToolButton::clicked, this, &MainWindow::elegirVideoA);
    connect(ui->actionAbrirVideoA, &QAction::triggered, this, [this] {
        ui->tabModos->setCurrentWidget(ui->tabBiblioteca);
        elegirVideoA();
    });
    connect(ui->btnCamaraA, &QToolButton::clicked, this, &MainWindow::abrirCamara);
    connect(ui->actionCamara, &QAction::triggered, this, &MainWindow::abrirCamara);
    connect(ui->btnCrearBiblioteca, &QPushButton::clicked, this, &MainWindow::crearBiblioteca);
    connect(ui->btnVerTeselas, &QPushButton::clicked, this, &MainWindow::mostrarBibliotecaActual);
    connect(ui->listBibliotecas, &QListWidget::currentRowChanged, this, [this](int) {
        actualizarSeleccionBiblioteca();
    });
    connect(ui->checkTodasTeselas, &QCheckBox::toggled, this, [this](bool todas) {
        ui->spinMaxTeselas->setEnabled(!todas);
        actualizarEstimacion();
    });
    connect(ui->spinTamTesela, &QSpinBox::valueChanged, this, [this] { actualizarEstimacion(); });
    connect(ui->spinMaxTeselas, &QSpinBox::valueChanged, this, [this] { actualizarEstimacion(); });
    connect(ui->checkDuplicados, &QCheckBox::toggled, this, [this] { actualizarEstimacion(); });

    // fotomosaico
    connect(ui->btnImagen, &QToolButton::clicked, this, &MainWindow::elegirImagen);
    connect(ui->actionAbrirImagen, &QAction::triggered, this, &MainWindow::elegirImagen);
    connect(ui->btnGenerarFoto, &QPushButton::clicked, this, &MainWindow::generarFotomosaico);
    for (QSpinBox *s : {ui->spinColumnasFoto, ui->spinTamCeldaFoto, ui->spinSolapeFoto})
        connect(s, &QSpinBox::valueChanged, this, &MainWindow::actualizarTamResultado);
    connect(ui->comboMezclaFoto, &QComboBox::currentIndexChanged, this, [this](int i) {
        // sin solape la mezcla no cambia nada: se pone un cuarto de tesela (hasta 16 px)
        if (static_cast<Blend>(i) != Blend::HardCut && ui->spinSolapeFoto->value() == 0) {
            const QSignalBlocker bloqueo(ui->spinSolapeFoto);
            ui->spinSolapeFoto->setValue(std::clamp(ui->spinTamCeldaFoto->value() / 4, 1, 16));
        }
        actualizarTamResultado();
        // si ya hay mosaico se rehace para que se vea el cambio
        if (!m_mosaico.empty())
            generarFotomosaico();
    });

    // vista
    connect(ui->tabModos, &QTabWidget::currentChanged, this, [this] {
        // la comparacion abierta es de otra pestaña: se vuelve al resultado
        if (ui->stackVista->currentWidget() == ui->pageFiltro && !modoFoto())
            ui->stackVista->setCurrentWidget(ui->pageResultado);
        actualizarVista();
        actualizarControles();
    });
    connect(ui->comboVista, &QComboBox::currentIndexChanged, this, [this] { actualizarVista(); });
    connect(ui->btnZoomAjustar, &QToolButton::clicked, this, [this] { ajustarVista(); });
    connect(ui->btnZoomMas, &QToolButton::clicked, this, [this] { m_vista->zoomIn(); });
    connect(ui->btnZoomMenos, &QToolButton::clicked, this, [this] { m_vista->zoomOut(); });
    connect(ui->btnGuardarPng, &QPushButton::clicked, this, &MainWindow::guardarPng);
    connect(ui->actionGuardarPng, &QAction::triggered, this, &MainWindow::guardarPng);

    // filtros
    connect(m_filtrosFoto, &PanelFiltros::cambiado, this, &MainWindow::filtrosCambiados);
    connect(m_filtrosFoto, &PanelFiltros::compararPedido, this, &MainWindow::abrirComparacion);
    connect(m_filtrosFoto, &PanelFiltros::quitadosTodos, this, [this] {
        if (ui->stackVista->currentWidget() == ui->pageFiltro) {
            ui->stackVista->setCurrentWidget(ui->pageResultado);
            actualizarVista();
        }
    });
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
            m_comparando = false;
        }
    });
    // arrastrar sobre la imagen tambien mueve la division
    ui->vistaFiltro->viewport()->installEventFilter(this);
    ui->vistaFiltro->viewport()->setCursor(Qt::SplitHCursor);

    connect(ui->btnCancelar, &QPushButton::clicked, this, [this] {
        if (m_cancel) {
            m_cancel->store(true);
            ui->btnCancelar->setEnabled(false);
            ui->labelEtapa->setText(tr("Cancelando..."));
        }
    });
    ui->labelEtapa->setText(tr("Etapa 2: fotomosaico y filtros de histograma"));
    ui->statusbar->showMessage(tr("Biblioteca y Foto disponibles; Vídeo está bloqueado."));
    actualizarEstimacion();
    actualizarTamResultado();
    actualizarControles();
}

MainWindow::~MainWindow()
{
    detenerTrabajo();
    delete ui;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    detenerTrabajo();
    event->accept();
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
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

void MainWindow::detenerTrabajo()
{
    if (m_cancel)
        m_cancel->store(true);
    if (m_hilo) {
        m_hilo->quit();
        m_hilo->wait();
    }
}

void MainWindow::elegirVideoA()
{
    if (m_trabajando)
        return;
    const QString nombre = QFileDialog::getOpenFileName(
        this, tr("Elegir vídeo A"), {}, tr("Vídeos (*.avi *.mp4 *.mkv *.mov *.webm *.wmv *.m4v);;Todos los ficheros (*)"));
    if (nombre.isEmpty())
        return;
    cargarVideoA(nombre);
}

void MainWindow::cargarVideoA(const QString &nombre)
{
    m_video = ruta(nombre);
    m_infoVideo = probeVideo(m_video);
    ui->editVideoA->setText(QFileInfo(nombre).fileName());
    ui->editVideoA->setToolTip(nombre);
    if (m_infoVideo.ok) {
        ui->labelInfoVideoA->setText(tr("%1 × %2 · %3 FPS · %4 s")
            .arg(m_infoVideo.size.width).arg(m_infoVideo.size.height)
            .arg(m_infoVideo.fps, 0, 'f', 2).arg(m_infoVideo.duration, 0, 'f', 1));
    } else {
        ui->labelInfoVideoA->setText(tr("No se pudo leer la información del vídeo."));
    }

    ui->listBibliotecas->clear();
    ui->labelEstadoBiblioteca->setText(tr("Buscando bibliotecas guardadas..."));
    actualizarListaBibliotecas();
    actualizarEstimacion();
    actualizarControles();
}

void MainWindow::abrirCamara()
{
    if (m_trabajando)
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
    ui->listBibliotecas->clear();
    if (m_video.empty())
        return;

    LibraryCache cache(ruta(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)) / "bibliotecas");
    int fila = -1;
    for (const auto &lib : cache.list(m_video)) {
        auto *item = new QListWidgetItem(tr("%1 px · %2 teselas").arg(lib.params.tileSize).arg(lib.count));
        item->setData(Qt::UserRole, QString::fromStdWString(lib.dir.wstring()));
        ui->listBibliotecas->addItem(item);
        if (!seleccionar.isEmpty() && item->data(Qt::UserRole).toString() == seleccionar)
            fila = ui->listBibliotecas->count() - 1;
    }
    if (fila < 0 && ui->listBibliotecas->count() > 0)
        fila = 0;
    if (fila >= 0)
        ui->listBibliotecas->setCurrentRow(fila);
    else {
        ui->labelEstadoBiblioteca->setText(tr("Aún no hay bibliotecas para este vídeo."));
        ui->btnVerTeselas->setEnabled(false);
    }
}

void MainWindow::actualizarSeleccionBiblioteca()
{
    const auto *item = ui->listBibliotecas->currentItem();
    m_biblioteca.reset();
    m_hoja.release();
    if (item) {
        try {
            m_biblioteca = std::make_shared<TileLibrary>(TileLibrary::load(ruta(item->data(Qt::UserRole).toString())));
            ui->labelEstadoBiblioteca->setText(tr("Hoja de teselas · %1 teselas · %2 px")
                .arg(m_biblioteca->size()).arg(m_biblioteca->tileSize()));
        } catch (const std::exception &e) {
            QMessageBox::warning(this, tr("No se pudo abrir la biblioteca"), QString::fromUtf8(e.what()));
        }
    }
    // por defecto se pinta con teselas del tamano de la biblioteca (lo mas nitido)
    if (m_biblioteca) {
        ui->spinTamCeldaFoto->setValue(m_biblioteca->tileSize());
        // FLANN solo compensa con bibliotecas grandes (medido: a partir de unas 10 000)
        ui->comboBusquedaFoto->setCurrentIndex(m_biblioteca->size() > kTeselasFlann ? 1 : 0);
    }
    actualizarTamResultado();
    actualizarVista();
    actualizarControles();
}

void MainWindow::crearBiblioteca()
{
    if (m_video.empty() || !m_infoVideo.ok || m_trabajando)
        return;

    ExtractionParams params;
    params.tileSize = ui->spinTamTesela->value();
    params.maxTiles = ui->checkTodasTeselas->isChecked() ? 0 : ui->spinMaxTeselas->value();
    params.dropDuplicates = ui->checkDuplicados->isChecked();
    const auto video = m_video;
    const auto raiz = ruta(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)) / "bibliotecas";
    auto carpeta = std::make_shared<std::filesystem::path>();

    lanzarTrabajo(tr("Creando biblioteca"), [video, raiz, params, carpeta](Worker &w) {
        const CancelFn cancelar = [&w] { return w.isCancelled(); };
        const ProgressFn progreso = [&w](int pct, const std::string &msg) {
            w.report(pct * 85 / 100, QString::fromStdString(msg));
        };
        TileLibrary lib;
        lib.info.params = params;
        LibraryCache::fillVideoInfo(video, lib.info);
        lib.tiles = extractTiles(video, lib.info.params, progreso, cancelar);
        if (lib.empty())
            throw std::runtime_error("El vídeo no ha producido teselas.");
        lib.computeDescriptors([&w](int pct, const std::string &msg) {
            w.report(85 + pct / 10, QString::fromStdString(msg));
        }, cancelar);
        lib.computeStats();
        checkCancel(cancelar);
        w.report(95, tr("Guardando biblioteca..."));
        LibraryCache cache(raiz);
        *carpeta = cache.store(video, lib);
    }, [this, carpeta] {
        actualizarListaBibliotecas(QString::fromStdWString(carpeta->wstring()));
        ui->labelEtapa->setText(tr("Biblioteca lista"));
        ui->statusbar->showMessage(tr("Biblioteca guardada automáticamente."), 5000);
    });
}

void MainWindow::lanzarTrabajo(const QString &titulo, Worker::Job trabajo, std::function<void()> alTerminar)
{
    auto *hilo = new QThread(this);
    auto *worker = new Worker(std::move(trabajo));
    worker->moveToThread(hilo);
    m_cancel = worker->cancelFlag();
    m_hilo = hilo;
    m_trabajando = true;
    ui->progressBar->setValue(0);
    ui->labelEtapa->setText(titulo + "...");
    ui->statusbar->showMessage(titulo + "...");

    connect(hilo, &QThread::started, worker, &Worker::run);
    connect(worker, &Worker::progress, this, [this](int pct, const QString &msg) {
        ui->progressBar->setValue(pct);
        ui->labelEtapa->setText(msg);
    });
    connect(worker, &Worker::finished, this, [this, alTerminar] {
        ui->progressBar->setValue(100);
        alTerminar();
    });
    connect(worker, &Worker::cancelled, this, [this, titulo] {
        ui->progressBar->setValue(0);
        ui->labelEtapa->setText(tr("Cancelado"));
        ui->statusbar->showMessage(tr("Cancelado: %1").arg(titulo), 5000);
    });
    connect(worker, &Worker::failed, this, [this, titulo](const QString &error) {
        ui->progressBar->setValue(0);
        ui->labelEtapa->setText(tr("Error"));
        ui->statusbar->showMessage(error, 7000);
        QMessageBox::warning(this, titulo, error);
    });

    connect(worker, &Worker::finished, hilo, &QThread::quit, Qt::DirectConnection);
    connect(worker, &Worker::cancelled, hilo, &QThread::quit, Qt::DirectConnection);
    connect(worker, &Worker::failed, hilo, &QThread::quit, Qt::DirectConnection);
    connect(hilo, &QThread::finished, worker, &QObject::deleteLater);
    connect(hilo, &QThread::finished, this, [this, hilo] {
        m_trabajando = false;
        m_cancel.reset();
        m_hilo = nullptr;
        actualizarControles();
        hilo->deleteLater();
    });
    actualizarControles();
    hilo->start();
}

void MainWindow::actualizarControles()
{
    const bool libre = !m_trabajando;
    const bool hayBiblioteca = m_biblioteca != nullptr;
    const bool hayImagen = !m_imagen.empty();
    ui->btnVideoA->setEnabled(libre);
    ui->actionAbrirVideoA->setEnabled(libre);
    ui->btnCamaraA->setEnabled(libre);
    ui->actionCamara->setEnabled(libre);
    ui->listBibliotecas->setEnabled(libre);
    ui->groupExtraccion->setEnabled(libre && m_infoVideo.ok);
    ui->btnCrearBiblioteca->setEnabled(libre && m_infoVideo.ok);
    ui->btnVerTeselas->setEnabled(libre && hayBiblioteca);
    ui->btnCancelar->setEnabled(m_trabajando);
    ui->progressBar->setEnabled(true);
    ui->btnZoomMas->setEnabled(m_vista->hasImage());
    ui->btnZoomMenos->setEnabled(m_vista->hasImage());
    ui->btnZoomAjustar->setEnabled(m_vista->hasImage());

    // fotomosaico
    ui->btnImagen->setEnabled(libre);
    ui->actionAbrirImagen->setEnabled(libre);
    ui->groupParamFoto->setEnabled(libre);
    ui->btnGenerarFoto->setEnabled(libre && hayBiblioteca && hayImagen);
    ui->btnGenerarFoto->setToolTip(!hayBiblioteca ? tr("Falta crear o elegir una biblioteca en la pestaña Biblioteca")
                                   : !hayImagen   ? tr("Falta elegir la imagen objetivo")
                                                  : QString());
    m_filtrosFoto->setHabilitado(libre, hayImagen);

    const bool foto = modoFoto();
    ui->comboVista->setEnabled(foto);
    const bool guardar = libre && foto && !m_resultado.empty();
    ui->btnGuardarPng->setEnabled(guardar);
    ui->actionGuardarPng->setEnabled(guardar);
}

void MainWindow::mostrarBibliotecaActual()
{
    if (!m_biblioteca)
        return;
    ui->tabModos->setCurrentWidget(ui->tabBiblioteca);
    ui->stackVista->setCurrentWidget(ui->pageResultado);
    actualizarVista();
    m_vista->fit();
}

void MainWindow::actualizarEstimacion()
{
    ui->spinMaxTeselas->setEnabled(!ui->checkTodasTeselas->isChecked());
    if (!m_infoVideo.ok) {
        ui->labelAyudaExtraccion->setText(tr("Se recorre todo el vídeo y se eligen las teselas con los colores más variados."));
        return;
    }
    ExtractionParams params;
    params.tileSize = ui->spinTamTesela->value();
    params.maxTiles = ui->checkTodasTeselas->isChecked() ? 0 : ui->spinMaxTeselas->value();
    params.dropDuplicates = ui->checkDuplicados->isChecked();
    const auto plan = planExtraction(m_infoVideo.size, m_infoVideo.frames, m_infoVideo.fps, params);
    ui->labelAyudaExtraccion->setText(tr("Mirará ~%1 fotogramas · disco ~%2 MB · memoria ~%3 MB.")
        .arg(plan.frames).arg(plan.diskMB, 0, 'f', 0).arg(plan.memoryMB, 0, 'f', 0));
}

void MainWindow::ajustarVista()
{
    m_vista->fit();
}

// ---------------------------------------------------------------- fotomosaico

void MainWindow::elegirImagen()
{
    if (m_trabajando)
        return;
    const QString fichero = QFileDialog::getOpenFileName(
        this, tr("Elegir imagen objetivo"), m_ultimaCarpeta,
        tr("Imágenes (*.png *.jpg *.jpeg *.bmp *.tif *.tiff *.webp);;Todos los ficheros (*)"));
    if (fichero.isEmpty())
        return;
    m_ultimaCarpeta = QFileInfo(fichero).absolutePath();

    const cv::Mat img = readImage(ruta(fichero));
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
                                    m_biblioteca ? m_biblioteca->tileSize() : 0, aviso);
    ponerAviso(ui->labelTamResultadoFoto, txt, aviso);
}

void MainWindow::generarFotomosaico()
{
    if (!m_biblioteca || m_imagen.empty() || m_trabajando)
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
            ui->labelEtapa->setText(tr("Listo"));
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

// ---------------------------------------------------------------- vista

bool MainWindow::modoBiblioteca() const
{
    return ui->tabModos->currentWidget() == ui->tabBiblioteca;
}

bool MainWindow::modoFoto() const
{
    return ui->tabModos->currentWidget() == ui->tabFotomosaico;
}

void MainWindow::actualizarVista()
{
    cv::Mat mostrar;
    const int modo = ui->comboVista->currentIndex(); // 0 resultado, 1 original, 2 lado a lado
    if (modoBiblioteca()) {
        if (m_hoja.empty() && m_biblioteca)
            m_hoja = m_biblioteca->atlas();
        mostrar = m_hoja;
    } else if (modoFoto()) {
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
    ui->btnZoomMas->setEnabled(m_vista->hasImage());
    ui->btnZoomMenos->setEnabled(m_vista->hasImage());
    ui->btnZoomAjustar->setEnabled(m_vista->hasImage());
}

void MainWindow::guardarPng()
{
    if (!modoFoto() || m_resultado.empty())
        return;
    QString fichero = QFileDialog::getSaveFileName(this, tr("Guardar imagen"), m_ultimaCarpeta + "/mosaico.png", tr("PNG (*.png)"));
    if (fichero.isEmpty())
        return;
    if (!fichero.endsWith(".png", Qt::CaseInsensitive))
        fichero += ".png";
    if (!writeImage(ruta(fichero), m_resultado))
        QMessageBox::warning(this, tr("Guardar imagen"), tr("No se ha podido guardar:\n%1").arg(fichero));
    else
        statusBar()->showMessage(tr("Guardado en %1").arg(fichero), 5000);
}

// ---------------------------------------------------------------- filtros

void MainWindow::filtrosCambiados(bool soloVistaPrevia)
{
    // los parametros se aplican al confirmar sus ajustes
    if (!soloVistaPrevia) {
        if (!(m_comparando && ui->stackVista->currentWidget() == ui->pageFiltro))
            recalcularResultado();
        if (modoFoto() && ui->stackVista->currentWidget() == ui->pageResultado) {
            if (!m_resultado.empty()) {
                const QSignalBlocker bloqueo(ui->comboVista);
                ui->comboVista->setCurrentIndex(0); // para que se vea el filtro
            }
            actualizarVista();
        }
    }
    if (m_comparando)
        actualizarFiltro(false);
    actualizarControles();
}

void MainWindow::abrirComparacion()
{
    if (baseFoto().empty())
        return;
    m_comparando = true;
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
    const cv::Mat base = baseFoto();
    if (base.empty()) return;
    const std::vector<FilterStep> pasos = m_filtrosFoto->pasos();
    const bool bandas = ui->comboModoComparar->currentIndex() != 0;
    if (!reutilizarResultado) m_resultado.release();
    m_fuenteFiltro.release();
    m_filtrada.release();
    auto comparacion = compareFilters(base, pasos, bandas, 2400, m_resultado);
    m_resultado = pasos.empty() ? m_mosaico : comparacion.fullResult;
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
    for (const PanelFiltros::Info &f : m_filtrosFoto->activos()) {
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
