#include "ui/CamaraDialog.h"
#include "ui_CamaraDialog.h"

#include "ui/ImageView.h"

#include <QApplication>
#include <QFile>
#include <QLocale>
#include <QPushButton>
#include <QTimer>

#include <filesystem>

CamaraDialog::CamaraDialog(const QString &rutaGrabacion, QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::CamaraDialog)
    , m_timer(new QTimer(this))
    , m_ruta(rutaGrabacion)
{
    ui->setupUi(this);
    m_vista = new ImageView(ui->vistaCamara);
    ui->buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Usar"));
    ui->buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("Cancelar"));

    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &CamaraDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &CamaraDialog::reject);
    connect(ui->btnGrabar, &QPushButton::clicked, this, [this] { m_rec.isOpen() ? parar() : grabar(); });
    connect(m_timer, &QTimer::timeout, this, &CamaraDialog::leer);

    aviso(tr("Abriendo la cámara..."), false);
    actualizarBotones();
    // se abre al ensenarse
    QTimer::singleShot(0, this, &CamaraDialog::abrir);
}

CamaraDialog::~CamaraDialog()
{
    cerrarCamara();
    delete ui;
}

void CamaraDialog::abrir()
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        // directshow tarda un par de segundos en abrir
        m_cap = openCamera();
    } catch (const std::exception &) {
        m_cap.release();
    }
    QApplication::restoreOverrideCursor();
    if (!m_cap.isOpened()) {
        aviso(tr("No se puede abrir la cámara. Comprueba que está conectada y que no la usa otro programa."), true);
        actualizarBotones();
        return;
    }
    m_ultimo.release();
    m_leidos = 0;
    m_fps = 0.0;
    m_relojFps.start();
    m_timer->start(10);
    aviso(tr("Esperando imagen..."), false);
    actualizarBotones();
}

void CamaraDialog::leer()
{
    cv::Mat frame;
    if (!m_cap.read(frame) || frame.empty()) {
        m_timer->stop();
        if (m_rec.isOpen())
            parar();
        aviso(tr("La cámara ha dejado de dar imagen."), true);
        actualizarBotones();
        return;
    }
    m_ultimo = frame;
    m_vista->setImage(frame);
    if (m_rec.isOpen())
        m_rec.push(frame, m_reloj.elapsed() / 1000.0);

    // fps medidos cada segundo
    ++m_leidos;
    if (m_relojFps.elapsed() >= 1000) {
        m_fps = m_leidos * 1000.0 / m_relojFps.restart();
        m_leidos = 0;
    }
    QString txt = tr("%1 × %2 px").arg(frame.cols).arg(frame.rows);
    if (m_fps > 0.0)
        txt += tr(" · %1 FPS").arg(QLocale().toString(m_fps, 'f', 0));
    if (m_rec.isOpen())
        txt += tr(" · ● grabando %1 s").arg(QLocale().toString(m_rec.seconds(), 'f', 1));
    else if (m_grabado)
        txt += tr("\nGrabación lista: %1 s. Pulsa «Usar» o vuelve a grabar.").arg(QLocale().toString(m_rec.seconds(), 'f', 1));
    aviso(txt, false);
    if (m_leidos == 1)
        actualizarBotones();
}

void CamaraDialog::grabar()
{
    if (m_ultimo.empty() || m_ruta.isEmpty())
        return;
    try {
        m_rec.open(std::filesystem::path(m_ruta.toStdWString()), cameraFps(m_cap), m_ultimo.size());
    } catch (const std::exception &e) {
        aviso(QString::fromUtf8(e.what()), true);
        return;
    }
    m_grabado = false;
    m_reloj.start();
    m_rec.push(m_ultimo, 0.0);
    ui->btnGrabar->setText(tr("■ Parar"));
    actualizarBotones();
}

void CamaraDialog::parar()
{
    try {
        m_rec.close();
        m_grabado = m_rec.frames() > 0;
    } catch (const std::exception &e) {
        aviso(QString::fromUtf8(e.what()), true);
        m_grabado = false;
    }
    ui->btnGrabar->setText(tr("● Grabar"));
    actualizarBotones();
}

void CamaraDialog::cerrarCamara()
{
    m_timer->stop();
    if (m_rec.isOpen())
        m_rec.cancel();
    m_cap.release();
}

void CamaraDialog::accept()
{
    if (m_rec.isOpen())
        parar();
    if (!m_grabado)
        return;
    cerrarCamara();
    QDialog::accept();
}

void CamaraDialog::reject()
{
    cerrarCamara();
    // lo grabado y no usado no se queda
    if (!m_ruta.isEmpty())
        QFile::remove(m_ruta);
    m_grabado = false;
    QDialog::reject();
}

void CamaraDialog::aviso(const QString &txt, bool error)
{
    ui->labelEstadoCamara->setText(txt);
    ui->labelEstadoCamara->setStyleSheet(error ? "color: #e0a030;" : QString());
}

void CamaraDialog::actualizarBotones()
{
    const bool imagen = m_timer->isActive() && !m_ultimo.empty();
    const bool grabando = m_rec.isOpen();
    ui->btnGrabar->setEnabled(grabando || imagen);
    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(m_grabado || grabando);
}
