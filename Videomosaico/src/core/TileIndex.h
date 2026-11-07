#pragma once

#include "core/TileDescriptor.h"
#include "core/TileLibrary.h"

#include <memory>
#include <utility>
#include <vector>

namespace cv::flann {
class Index;
}

// candidata: distancia al cuadrado (ya ponderada) e id de tesela
using Candidate = std::pair<float, int>;

// busca las teselas mas parecidas a un descriptor, recorriendo todas o con FLANN (kd-tree)
class TileIndex {
public:
    TileIndex(const TileLibrary& lib, double alpha, bool useFlann);
    ~TileIndex();

    int size() const { return m_features.rows; }
    bool usesFlann() const { return m_flann != nullptr; }
    double buildSeconds() const { return m_buildSeconds; }

    // descriptor sin normalizar -> fila normalizada y ponderada
    cv::Mat query(const Descriptor& d) const;

    // las k mejores ordenadas de menor a mayor distancia
    void knn(const cv::Mat& q, int k, std::vector<Candidate>& out) const;

    // distancia al cuadrado de q a una tesela concreta
    float distance2(const cv::Mat& q, int id) const;

private:
    cv::Mat m_features;  // N x 5 continua, tiene que vivir mientras exista el indice
    cv::Mat m_mean;
    cv::Mat m_std;
    float m_weight[kDescSize] = {};
    std::unique_ptr<cv::flann::Index> m_flann;
    double m_buildSeconds = 0.0;
};
