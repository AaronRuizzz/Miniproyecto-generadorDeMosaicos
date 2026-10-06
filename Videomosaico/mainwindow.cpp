#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "core/LibraryCache.h"
#include "core/TileExtractor.h"
#include "ui/CamaraDialog.h"
#include "ui/ImageView.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QToolButton>
#include <QThread>

#include <memory>

namespace {
std::filesystem::path ruta(const QString &s)
{
    return std::filesystem::path(s.toStdWString());
}
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    setWindowTitle(tr("Videomosaico"));

    m_vista = new ImageView(ui->vistaPrincipal);
    ui->tabModos->setCurrentWidget(ui->tabBiblioteca);
    ui->stackVista->setCurrentWidget(ui->pageResultado);

    // se puede deslizar, pero los controles siguen bloqueados
    ui->contenidoVideomosaico->setEnabled(false);
    ui->contenidoFotomosaico->setEnabled(false);
    ui->tabModos->setTabToolTip(1, tr("Disponible en una etapa posterior"));
    ui->tabModos->setTabToolTip(2, tr("Disponible en una etapa posterior"));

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
    ui->btnExportarVideo->setEnabled(false);
    ui->progressBar->setEnabled(false);
    ui->btnCancelar->setEnabled(false);
    ui->pageFiltro->setEnabled(false);
    ui->actionAbrirVideoB->setEnabled(false);
    ui->actionAbrirImagen->setEnabled(false);
    ui->actionGuardarPng->setEnabled(false);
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
    connect(ui->btnZoomAjustar, &QToolButton::clicked, this, [this] { ajustarVista(); });
    connect(ui->btnZoomMas, &QToolButton::clicked, this, [this] { m_vista->zoomIn(); });
    connect(ui->btnZoomMenos, &QToolButton::clicked, this, [this] { m_vista->zoomOut(); });
    connect(ui->btnCancelar, &QPushButton::clicked, this, [this] {
        if (m_cancel) {
            m_cancel->store(true);
            ui->btnCancelar->setEnabled(false);
            ui->labelEtapa->setText(tr("Cancelando..."));
        }
    });
    ui->labelEtapa->setText(tr("Etapa 1: biblioteca de teselas"));
    ui->statusbar->showMessage(tr("Biblioteca de teselas disponible; Foto y Vídeo están bloqueados."));
    actualizarEstimacion();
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
    m_vista->clear();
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
    const bool hay = ui->listBibliotecas->currentItem() != nullptr;
    if (hay)
        mostrarBibliotecaActual();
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
    connect(worker, &Worker::cancelled, this, [this] {
        ui->progressBar->setValue(0);
        ui->labelEtapa->setText(tr("Cancelado"));
        ui->statusbar->showMessage(tr("Creación de biblioteca cancelada."), 5000);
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
    ui->btnVideoA->setEnabled(libre);
    ui->actionAbrirVideoA->setEnabled(libre);
    ui->btnCamaraA->setEnabled(libre);
    ui->actionCamara->setEnabled(libre);
    ui->listBibliotecas->setEnabled(libre);
    ui->groupExtraccion->setEnabled(libre && m_infoVideo.ok);
    ui->btnCrearBiblioteca->setEnabled(libre && m_infoVideo.ok);
    ui->btnVerTeselas->setEnabled(libre && ui->listBibliotecas->currentItem() != nullptr);
    ui->btnCancelar->setEnabled(m_trabajando);
    ui->progressBar->setEnabled(true);
    ui->btnZoomMas->setEnabled(m_vista->hasImage());
    ui->btnZoomMenos->setEnabled(m_vista->hasImage());
    ui->btnZoomAjustar->setEnabled(m_vista->hasImage());
}

void MainWindow::mostrarBibliotecaActual()
{
    const auto *item = ui->listBibliotecas->currentItem();
    if (!item)
        return;
    try {
        const auto path = ruta(item->data(Qt::UserRole).toString());
        const auto lib = TileLibrary::load(path);
        const cv::Mat atlas = lib.atlas();
        if (atlas.empty())
            return;
        m_vista->setImage(atlas);
        ui->labelEstadoBiblioteca->setText(tr("Hoja de teselas · %1 teselas · %2 px")
            .arg(lib.size()).arg(lib.tileSize()));
    } catch (const std::exception &e) {
        QMessageBox::warning(this, tr("No se pudo abrir la biblioteca"), QString::fromUtf8(e.what()));
    }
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
