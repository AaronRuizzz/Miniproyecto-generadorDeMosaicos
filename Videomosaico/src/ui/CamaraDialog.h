#pragma once

#include "core/Camera.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QString>

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

class ImageView;
class QTimer;

namespace Ui {
class CamaraDialog;
}

// ventana para grabar con la camara el video A
class CamaraDialog : public QDialog
{
    Q_OBJECT

public:
    // se graba en rutaGrabacion
    explicit CamaraDialog(const QString &rutaGrabacion, QWidget *parent = nullptr);
    ~CamaraDialog() override;

    QString video() const { return m_grabado ? m_ruta : QString(); }

public slots:
    void accept() override;
    void reject() override;

private:
    void abrir();
    void leer();
    void grabar();
    void parar();
    void cerrarCamara();
    void aviso(const QString &txt, bool error);
    void actualizarBotones();

    Ui::CamaraDialog *ui;
    ImageView *m_vista;
    QTimer *m_timer;
    QString m_ruta;
    cv::VideoCapture m_cap;
    cv::Mat m_ultimo;
    VideoRecorder m_rec;
    bool m_grabado = false;
    QElapsedTimer m_reloj;    // desde que se empezo a grabar
    QElapsedTimer m_relojFps; // para medir los fps de verdad
    int m_leidos = 0;
    double m_fps = 0.0;
};
