#include "core/TileIndex.h"

#include <opencv2/flann.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace {

constexpr int kTrees = 4;    // arboles del kd-tree
constexpr int kChecks = 128; // hojas que mira en cada busqueda (mas = mas exacto y lento)

} // namespace

TileIndex::TileIndex(const TileLibrary& lib, double alpha, bool useFlann)
{
    if (lib.empty())
        throw std::runtime_error("La biblioteca está vacía");

    // pesos para que color y textura cuenten igual aunque haya 3 y 2 componentes
    alpha = std::clamp(alpha, 0.0, 1.0);
    for (int j = 0; j < kDescSize; ++j)
        m_weight[j] = static_cast<float>(j < 3 ? std::sqrt((1.0 - alpha) / 3.0) : std::sqrt(alpha / 2.0));
    m_mean = lib.mean.clone();
    m_std = lib.stddev.clone();

    m_features = lib.normalize(lib.descriptors);
    for (int i = 0; i < m_features.rows; ++i)
        for (int j = 0; j < kDescSize; ++j)
            m_features.at<float>(i, j) *= m_weight[j];
    if (!m_features.isContinuous())
        m_features = m_features.clone();

    if (useFlann) {
        const auto t0 = std::chrono::steady_clock::now();
        m_flann = std::make_unique<cv::flann::Index>(m_features, cv::flann::KDTreeIndexParams(kTrees));
        m_buildSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    }
}

TileIndex::~TileIndex() = default;

cv::Mat TileIndex::query(const Descriptor& d) const
{
    cv::Mat q(1, kDescSize, CV_32F);
    for (int j = 0; j < kDescSize; ++j)
        q.at<float>(j) = (d[j] - m_mean.at<float>(j)) / m_std.at<float>(j) * m_weight[j];
    return q;
}

float TileIndex::distance2(const cv::Mat& q, int id) const
{
    const float* a = q.ptr<float>(0);
    const float* b = m_features.ptr<float>(id);
    float s = 0.0f;
    for (int j = 0; j < kDescSize; ++j)
        s += (a[j] - b[j]) * (a[j] - b[j]);
    return s;
}

void TileIndex::knn(const cv::Mat& q, int k, std::vector<Candidate>& out) const
{
    const int n = size();
    k = std::min(k, n);
    out.clear();
    if (k <= 0)
        return;

    if (m_flann) {
        // flann con L2 devuelve la distancia ya al cuadrado
        cv::Mat ids(1, k, CV_32S), dists(1, k, CV_32F);
        m_flann->knnSearch(q, ids, dists, k, cv::flann::SearchParams(kChecks));
        for (int i = 0; i < k; ++i) {
            const int id = ids.at<int>(i);
            if (id >= 0 && id < n)
                out.emplace_back(dists.at<float>(i), id);
        }
        std::sort(out.begin(), out.end());
        return;
    }

    // exhaustiva: todas contra la consulta y nos quedamos con las k primeras
    out.resize(n);
    for (int i = 0; i < n; ++i)
        out[i] = {distance2(q, i), i};
    std::partial_sort(out.begin(), out.begin() + k, out.end());
    out.resize(k);
}
