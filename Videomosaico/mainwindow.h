#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "core/TileExtractor.h"
#include "ui/Worker.h"

#include <QMainWindow>
#include <QPointer>

#include <filesystem>

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class ImageView;
class QThread;
class QCloseEvent;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void elegirVideoA();
    void cargarVideoA(const QString &nombre);
    // camara: lo grabado pasa a ser el video A
    void abrirCamara();
    void crearBiblioteca();
    void actualizarListaBibliotecas(const QString &seleccionar = {});
    void actualizarSeleccionBiblioteca();
    void mostrarBibliotecaActual();
    void actualizarEstimacion();
    void ajustarVista();
    void lanzarTrabajo(const QString &titulo, Worker::Job trabajo, std::function<void()> alTerminar);
    void actualizarControles();
    void detenerTrabajo();

    Ui::MainWindow *ui;
    std::filesystem::path m_video;
    VideoInfo m_infoVideo;
    ImageView *m_vista = nullptr;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    QPointer<QThread> m_hilo;
    bool m_trabajando = false;
};
#endif // MAINWINDOW_H
