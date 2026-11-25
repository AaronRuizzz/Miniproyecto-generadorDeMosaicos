#pragma once

#include "core/Filters.h"
#include "core/MosaicBuilder.h"

#include <filesystem>
#include <vector>

struct VideoParams {
    double start = 0.0;           // s desde el principio de B
    double duration = 3.0;        // s
    double fps = 10.0;            // fps de salida (como mucho los de B)
    MosaicParams mosaic;          // lo mismo que el fotomosaico: cada fotograma sale igual que en Foto
    bool temporal = true;         // coherencia temporal
    double lambda = 0.05;         // coste extra por cambiar de tesela
    bool resetOnCuts = true;      // olvidar lo anterior en los cortes de escena
    double cutThreshold = 0.12;   // diferencia media (0-1) entre fotogramas seguidos que se toma como corte
};

struct FrameInfo {
    int sourceFrame = 0;      // fotograma de B
    double time = 0.0;        // s en B
    bool cut = false;         // se detecto corte de escena
    double changed = 0.0;     // % de celdas que cambian de tesela respecto al anterior
    double distance = 0.0;    // distancia media de apariencia (raiz del coste)
    double msSelect = 0.0;    // describir + buscar
    double msCompose = 0.0;   // pegar + mezclar
    double msWrite = 0.0;     // escribir los dos videos
};

struct VideoResult {
    std::vector<FrameInfo> frames;
    double fps = 0.0;
    double inputFps = 0.0;
    cv::Size size;
    int cols = 0;
    int rows = 0;
    double firstTime = 0.0;   // intervalo de B usado de verdad
    double lastTime = 0.0;
    // resumen
    double changedMean = 0.0;  // sin contar el primero ni los cortes
    double distanceMean = 0.0;
    double msPerFrame = 0.0;
    int cuts = 0;
};

// como se ve B de verdad: sin bandas negras y con pixeles cuadrados (en los DVD no lo son)
struct VideoView {
    cv::Rect content;           // zona sin bandas negras
    int sarNum = 1, sarDen = 1; // forma de cada pixel (ancho:alto)
    double sar() const { return static_cast<double>(sarNum) / sarDen; }
    cv::Size size() const;      // lo que se ve con pixeles cuadrados
};
VideoView videoView(const std::filesystem::path& video,
                    const ProgressFn& progress = {}, const CancelFn& cancel = {});
cv::Mat viewFrame(const cv::Mat& frame, const VideoView& view);

// tamano del video: el del fotomosaico de un fotograma de B (columnas x tesela), en pares para el mp4
cv::Size videoMosaicSize(cv::Size source, const MosaicParams& p, int tileSize);

// que fotogramas de B tocan: t_j = t0 + j/Fout y el indice round(t_j * Fin)
std::vector<int> sampleFrames(double fpsIn, int totalFrames, double start, double duration, double fpsOut);

// diferencia media (0-1) entre dos fotogramas en miniatura gris, para los cortes de escena
double frameDifference(const cv::Mat& a, const cv::Mat& b);

// videomosaico de un fragmento de B: cada fotograma (visto con videoView) es su fotomosaico (+ coherencia temporal).
// escribe el mosaico y el objetivo (mismo tam y fps) en avi MJPG. se escribe en ficheros temporales y se renombran al acabar (si se cancela no queda nada)
VideoResult buildVideoMosaic(const std::filesystem::path& videoB, const TileLibrary& lib, const VideoParams& params,
                             const std::filesystem::path& outMosaic, const std::filesystem::path& outTarget,
                             const ProgressFn& progress = {}, const CancelFn& cancel = {});

// copia un video aplicando filtros (.avi = MJPG, .mp4 = mp4v). avi sin filtros = copia tal cual
void exportVideo(const std::filesystem::path& in, const std::filesystem::path& out,
                 const std::vector<FilterStep>& filters, const ProgressFn& progress = {}, const CancelFn& cancel = {});
