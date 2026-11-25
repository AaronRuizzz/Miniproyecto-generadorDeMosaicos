#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QString>

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

#include <functional>
#include <memory>
#include <vector>

#include "core/Filters.h"
#include "core/MosaicBuilder.h"
#include "core/TileExtractor.h"
#include "core/VideoMosaic.h"
#include "ui/Worker.h"

class ImageView;
class LibraryCache;
class PanelFiltros;
class HistogramPanel;
class QThread;
class QLockFile;
class QTimer;
class TileLibrary;

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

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
    // biblioteca
    void elegirVideoA();
    void cargarVideoA(const QString &fichero);
    void abrirCamara();
    void actualizarListaBibliotecas(const QString &seleccionar = {});
    void seleccionarBiblioteca();
    void crearBiblioteca();
    void eliminarBiblioteca();
    void verTeselas();
    ExtractionParams parametrosExtraccion() const;
    void actualizarEstimacion();

    // fotomosaico
    void elegirImagen();
    MosaicParams parametrosFoto() const;
    void actualizarTamResultado();
    void generarFotomosaico();
    const cv::Mat &baseFoto() const;
    void recalcularResultado();

    // videomosaico
    void elegirVideoB();
    bool mostrarPreviaB(int i);
    void inicioCambiado();
    bool viendoPrevia() const;
    cv::Mat previaB() const;
    void refrescarComparacionVideo();
    cv::Size tamVideo() const;
    void actualizarTamVideo();
    void actualizarFragmento();
    VideoParams parametrosVideo() const;
    void copiarAjustesFoto();
    void generarVideo();
    void exportarVideo();
    void abrirResultadoVideo(const QString &mosaico, const QString &objetivo);
    void cerrarResultadoVideo();
    bool mostrarFotograma(int i);
    void actualizarPosicionVideo(int i, int total, double fps);
    void reproducir(bool si);

    // vista
    bool modoVideo() const;
    bool modoBiblioteca() const;
    const cv::Mat &hojaTeselas();
    void actualizarVista();
    void guardarPng();

    // comparacion de filtros (foto o video)
    void abrirComparacion(PanelFiltros *panel);
    void cambiarModoComparar();
    void actualizarFiltro(bool reutilizarResultado = true);
    void actualizarComparacion();
    void filtrosCambiados(PanelFiltros *panel, bool soloVistaPrevia);

    // trabajos largos en otro hilo
    void lanzarTrabajo(const QString &titulo, Worker::Job trabajo, std::function<void()> alTerminar);
    void actualizarControles();
    void limpiarTemporalesViejos();

    Ui::MainWindow *ui;
    ImageView *m_vista;
    ImageView *m_vistaFiltro;
    HistogramPanel *m_histogramas;
    PanelFiltros *m_filtrosFoto;
    PanelFiltros *m_filtrosVideo;
    PanelFiltros *m_comparando = nullptr; // panel que se esta comparando
    std::unique_ptr<LibraryCache> m_cache;
    std::shared_ptr<TileLibrary> m_biblioteca;
    cv::Mat m_hoja;               // hoja de teselas de la activa (se hace la primera vez que se ve)
    QString m_videoA;
    VideoInfo m_infoVideoA;
    QString m_ultimaCarpeta;

    // foto
    cv::Mat m_imagen;       // imagen objetivo tal cual se carga
    cv::Mat m_mosaico;      // mosaico sin filtros
    cv::Mat m_objetivo;     // objetivo al mismo tamano que el mosaico (lado a lado)
    cv::Mat m_resultado;    // lo que se ve y se guarda: mosaico + filtros activos

    // video
    QString m_videoB;
    VideoInfo m_infoVideoB;
    VideoView m_vistaB;           // B sin bandas negras y con pixeles cuadrados
    cv::VideoCapture m_capB;
    cv::Mat m_previewB;
    int m_fotogramaB = -1;
    bool m_finPrevia = false;
    bool m_verPrevia = false;     // se ve B aunque haya un video generado (al mover el inicio)
    QString m_dirTrabajo;         // carpeta temporal con los videos generados
    std::unique_ptr<QLockFile> m_candado; // dice que la carpeta es de esta ejecucion
    int m_numGenerado = 0;
    QString m_videoMosaico;       // resultado sin filtros
    QString m_videoObjetivo;      // B recortado al mismo tamano
    VideoResult m_resumenVideo;
    bool m_hayVideo = false;
    cv::VideoCapture m_capMosaico;
    cv::VideoCapture m_capObjetivo;
    int m_numFotogramas = 0;
    int m_fotograma = -1;
    cv::Mat m_fotoMosaico;
    cv::Mat m_fotoObjetivo;
    QTimer *m_timer;

    cv::Mat m_fuenteFiltro; // vista reducida, histograma sobre la base completa
    cv::Mat m_filtrada;

    Worker *m_worker = nullptr;
    QThread *m_hilo = nullptr;
};
#endif // MAINWINDOW_H
