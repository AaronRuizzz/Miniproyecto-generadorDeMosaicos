#pragma once

#include "core/Tile.h"
#include "core/TileExtractor.h"

#include <filesystem>
#include <vector>

// de donde sale la biblioteca y con que parametros
struct LibraryInfo {
    std::string videoPath;   // utf8
    std::string videoSize;   // bytes
    std::string videoTime;   // fecha de modificacion
    ExtractionParams params;
    int version = 2;         // 1 = antiguas (solo recorte central del principio del video)
};

class TileLibrary {
public:
    LibraryInfo info;
    std::vector<Tile> tiles;
    cv::Mat descriptors;  // N x 5, CV_32F, sin normalizar
    cv::Mat mean;         // 1 x 5
    cv::Mat stddev;       // 1 x 5

    bool empty() const { return tiles.empty(); }
    int size() const { return static_cast<int>(tiles.size()); }
    int tileSize() const { return info.params.tileSize; }

    void computeDescriptors(const ProgressFn& progress = {}, const CancelFn& cancel = {});
    void computeStats();

    // descriptores normalizados con la media/desv de la biblioteca
    cv::Mat normalize(const cv::Mat& desc) const;

    // hoja de teselas (todas en una rejilla)
    cv::Mat atlas() const;

    void save(const std::filesystem::path& dir) const;
    static TileLibrary load(const std::filesystem::path& dir);
    // solo la cabecera, para la lista de bibliotecas
    static bool readInfo(const std::filesystem::path& dir, LibraryInfo& info, int& count);
};
