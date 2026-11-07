#pragma once

#include "core/TileIndex.h"
#include "core/TileLibrary.h"

#include <memory>
#include <vector>

// como se juntan las teselas que se solapan
enum class Blend {
    HardCut,   // cada pixel sale de una sola tesela (corte a mitad del solape)
    Feather,   // media con pesos en rampa en las zonas solapadas
    MultiBand  // piramides laplacianas: detalle de cada tesela y colores mezclados en las costuras
};

struct MosaicParams {
    double alpha = 0.2;        // peso de la textura (0 = solo color)
    bool avoidRepeats = true;  // no repetir tesela en las 8 vecinas
    int columns = 60;          // teselas a lo ancho
    double colorAdjust = 0.3;  // 0-1: cuanto se acerca el color medio de la tesela al de su celda
    int cellSize = 0;          // px de cada tesela en el resultado (0 = los de la biblioteca)
    int overlap = 0;           // px que se solapan dos teselas vecinas (en el resultado)
    Blend blend = Blend::HardCut;
    int bands = 2;             // niveles de la mezcla multibanda (con teselas pequenas mas niveles emborronan)
    bool useFlann = false;     // buscar con kd-tree en vez de mirar todas
};

struct MosaicResult {
    cv::Mat image;    // mosaico
    cv::Mat target;   // objetivo ya escalado/recortado (mismo tam que image)
    std::vector<Placement> placements;
    int cols = 0;
    int rows = 0;
};

// lo elegido para una imagen o fotograma (una entrada por celda, fila a fila)
struct Selection {
    std::vector<int> tiles;
    std::vector<cv::Vec3f> cellLab; // color medio de cada celda (para el ajuste de color)
    std::vector<float> cost;        // distancia al cuadrado de la elegida
};

// posiciones de las teselas en un lado: avance tile-overlap y la ultima pegada al borde
std::vector<int> gridPositions(int length, int tile, int overlap);

// tamano del mosaico para una imagen: columns teselas de cell px a lo ancho y las filas que salgan
cv::Size mosaicSize(cv::Size image, int columns, int cell, int overlap);

// escala para cubrir size y recorta el centro (sin deformar)
cv::Mat fitTarget(const cv::Mat& img, cv::Size size);

// escala el objetivo para que quepan justo columns x filas teselas (recorta lo que sobra)
cv::Mat prepareTarget(const cv::Mat& img, int tileSize, int columns);

// desplaza en Lab el color medio de la tesela hacia el de la celda (amount 0-1)
cv::Mat adjustColor(const cv::Mat& tile, const cv::Vec3f& tileLab, const cv::Vec3f& cellLab, double amount);

// indice + geometria fijos: se usa igual para una foto que para cada fotograma de un video
class MosaicEngine {
public:
    MosaicEngine(const TileLibrary& lib, const MosaicParams& params, cv::Size outSize);

    cv::Size size() const { return m_size; }
    int cols() const { return static_cast<int>(m_xs.size()); }
    int rows() const { return static_cast<int>(m_ys.size()); }
    int cells() const { return cols() * rows(); }
    const TileIndex& index() const { return *m_index; }

    // elige una tesela por celda. img es la imagen original (se ajusta sola al tamano).
    // prev = lo del fotograma anterior (nullptr = sin historia) y lambda el coste por cambiar
    Selection select(const cv::Mat& img, const Selection* prev = nullptr, double lambda = 0.0,
                     const ProgressFn& progress = {}, const CancelFn& cancel = {}) const;

    // pinta la seleccion con la mezcla elegida
    cv::Mat compose(const Selection& sel) const;

    std::vector<Placement> placements(const Selection& sel) const;

private:
    const TileLibrary& m_lib;
    MosaicParams m_params;
    std::unique_ptr<TileIndex> m_index;
    cv::Size m_size;      // resultado
    cv::Size m_work;      // donde se describen las celdas (al tam de la biblioteca)
    int m_cell = 0;
    std::vector<int> m_xs, m_ys;
};

MosaicResult buildMosaic(const cv::Mat& target, const TileLibrary& lib, const MosaicParams& params,
                         const ProgressFn& progress = {}, const CancelFn& cancel = {});
