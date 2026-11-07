#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "core/MosaicBuilder.h"
#include "core/TileExtractor.h"
#include "ui/Worker.h"

#include <QMainWindow>
#include <QPointer>

#include <opencv2/core.hpp>

#include <filesystem>
#include <memory>

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class HistogramPanel;
class ImageView;
class PanelFiltros;
class TileLibrary;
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
    bool eventFilter(QObject *obj, QEvent *event) override;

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

    // fotomosaico
    void elegirImagen();
    MosaicParams parametrosFoto() const;
    void actualizarTamResultado();
    void generarFotomosaico();
    const cv::Mat &baseFoto() const;
    void recalcularResultado();

    // vista
    bool modoBiblioteca() const;
    bool modoFoto() const;
    void actualizarVista();
    void guardarPng();

    void abrirComparacion();
    void cambiarModoComparar();
    void actualizarFiltro(bool reutilizarResultado = true);
    void actualizarComparacion();
    void filtrosCambiados(bool soloVistaPrevia);

    Ui::MainWindow *ui;
    std::filesystem::path m_video;
    VideoInfo m_infoVideo;
    ImageView *m_vista = nullptr;
    ImageView *m_vistaFiltro = nullptr;
    HistogramPanel *m_histogramas = nullptr;
    PanelFiltros *m_filtrosFoto = nullptr;
    bool m_comparando = false;
    std::shared_ptr<TileLibrary> m_biblioteca;
    cv::Mat m_hoja;         // hoja de teselas de la activa (se hace la primera vez que se ve)
    std::shared_ptr<std::atomic<bool>> m_cancel;
    QPointer<QThread> m_hilo;
    bool m_trabajando = false;

    // foto
    QString m_ultimaCarpeta;
    cv::Mat m_imagen;       // imagen objetivo tal cual se carga
    cv::Mat m_mosaico;      // mosaico sin filtros
    cv::Mat m_objetivo;     // objetivo al mismo tamano que el mosaico (lado a lado)
    cv::Mat m_resultado;    // lo que se ve y se guarda: mosaico + filtros activos

    cv::Mat m_fuenteFiltro; // vista reducida, histograma sobre la base completa
    cv::Mat m_filtrada;
};
#endif // MAINWINDOW_H
