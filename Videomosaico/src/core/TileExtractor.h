#pragma once

#include "core/Tile.h"

#include <filesystem>
#include <vector>

struct VideoInfo {
    bool ok = false;
    double fps = 0.0;
    int frames = 0;
    double duration = 0.0; // segundos
    cv::Size size;
};

struct ExtractionParams {
    int tileSize = 32;
    int maxTiles = 2000;         // 0 = todas las distintas (hasta la memoria reservada)
    bool dropDuplicates = true;
    double dupThreshold = 6.0;   // diferencia media (0-255) por debajo de esto = repetida
    double sampleSeconds = 0.0;  // no se elige: lo rellena extractTiles (separacion media entre fotogramas)
};

// lo que va a hacer extractTiles con un video (tambien para avisar en la interfaz)
struct ExtractionPlan {
    int crops = 1;          // recortes por fotograma
    int candidates = 0;     // candidatas como mucho
    int frames = 0;         // fotogramas que se miran
    double step = 1.0;      // cada cuantos fotogramas
    bool seek = false;      // salta por el video en vez de leerlo entero
    int maxFromVideo = 0;   // teselas que puede dar el video como mucho (sin descartar repetidas)
    double memoryMB = 0.0;  // memoria aprox al crearla
    double diskMB = 0.0;    // lo que ocupa guardada, aprox
};

ExtractionPlan planExtraction(cv::Size frameSize, int totalFrames, double fps, const ExtractionParams& params);

VideoInfo probeVideo(const std::filesystem::path& video);

// recorre todo el video, saca varios recortes por fotograma y se queda
// con las maxTiles teselas mas variadas
std::vector<Tile> extractTiles(const std::filesystem::path& video,
                               ExtractionParams& params,
                               const ProgressFn& progress = {},
                               const CancelFn& cancel = {});

// recortes cuadrados de una zona: 1 o 3 grandes (lado = lado corto) y una rejilla de la mitad
std::vector<cv::Rect> cropRects(const cv::Rect& area);

// quita las bandas negras (filas/columnas oscuras en todos los fotogramas)
cv::Rect contentRect(const std::vector<cv::Mat>& frames);

// lo mismo mirando unos fotogramas repartidos por el video (vacio si no se puede abrir)
cv::Rect videoContentRect(const std::filesystem::path& video,
                          const ProgressFn& progress = {}, const CancelFn& cancel = {});

// recorte cuadrado central + reescalado (lo usa tambien el test)
cv::Mat makeTileImage(const cv::Mat& frame, int tileSize);

// indices de las k filas mas separadas entre si (farthest point sampling)
std::vector<int> farthestPoints(const cv::Mat& points, int k, const CancelFn& cancel = {});
