#pragma once

#include "core/TileLibrary.h"

#include <filesystem>
#include <vector>

struct LibrarySummary {
    std::filesystem::path dir;
    ExtractionParams params;
    int count = 0;
    int version = 0;
};

// guarda las bibliotecas solas en disco:
// <raiz>/<video>_<hash>/<parametros>/{library.yml, atlas.png}
class LibraryCache {
public:
    explicit LibraryCache(std::filesystem::path root);

    std::filesystem::path videoDir(const std::filesystem::path& video) const;
    std::filesystem::path libraryDir(const std::filesystem::path& video, const ExtractionParams& p) const;

    std::vector<LibrarySummary> list(const std::filesystem::path& video) const;

    // rellena info.video* con los datos del fichero
    static void fillVideoInfo(const std::filesystem::path& video, LibraryInfo& info);

    // guarda en una carpeta temporal y luego renombra, asi no quedan a medias
    std::filesystem::path store(const std::filesystem::path& video, const TileLibrary& lib) const;
    static void remove(const std::filesystem::path& dir);

    static std::string paramsKey(const ExtractionParams& p);

private:
    std::filesystem::path m_root;
};
