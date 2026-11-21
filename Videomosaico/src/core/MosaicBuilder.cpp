#include "core/MosaicBuilder.h"
#include "core/TileDescriptor.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace {

constexpr int kRepeatRadius = 1;        // no repetir tesela en las 8 vecinas
constexpr int kCandidates = 24;         // mejores candidatas que se miran
constexpr int kRandomPick = 4;          // se sortea entre como mucho 4
constexpr float kTolerance = 0.5f;      // "casi igual de buena": hasta +50% de coste
constexpr float kToleranceAbs = 0.05f;

// "sorteo" fijo por celda: sale lo mismo si la celda ve lo mismo (en video no parpadea)
uint32_t cellHash(int r, int c)
{
    uint32_t h = static_cast<uint32_t>(r) * 73856093u ^ static_cast<uint32_t>(c) * 19349663u ^ 0x9e3779b9u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return h;
}

// donde empieza la zona propia de cada tesela: a mitad de cada solape
std::vector<int> ownBounds(const std::vector<int>& pos, int cell, int length)
{
    const int n = static_cast<int>(pos.size());
    std::vector<int> b(n + 1);
    b[0] = 0;
    for (int i = 1; i < n; ++i)
        b[i] = (pos[i] + pos[i - 1] + cell) / 2;
    b[n] = length;
    return b;
}

// peso en rampa a lo largo de un lado (1 en el centro, baja en los solapes con vecinas)
std::vector<float> ramp(const std::vector<int>& pos, int i, int cell)
{
    const int n = static_cast<int>(pos.size());
    const int left = i > 0 ? pos[i - 1] + cell - pos[i] : 0;
    const int right = i + 1 < n ? pos[i] + cell - pos[i + 1] : 0;
    std::vector<float> w(cell, 1.0f);
    for (int t = 0; t < cell; ++t) {
        if (left > 0)
            w[t] = std::min(w[t], (t + 0.5f) / left);
        if (right > 0)
            w[t] = std::min(w[t], (cell - t - 0.5f) / right);
    }
    return w;
}

} // namespace

std::vector<int> gridPositions(int length, int tile, int overlap)
{
    std::vector<int> out;
    if (length < tile || tile <= 0)
        return out;
    const int step = std::max(1, tile - std::clamp(overlap, 0, tile - 1));
    for (int p = 0; p + tile <= length; p += step)
        out.push_back(p);
    if (out.back() != length - tile)
        out.push_back(length - tile); // la ultima pegada al borde (solapa un poco mas)
    return out;
}

cv::Size mosaicSize(cv::Size image, int columns, int cell, int overlap)
{
    const int step = std::max(1, cell - std::clamp(overlap, 0, cell - 1));
    const int width = cell + (std::max(1, columns) - 1) * step;
    const double h = image.height * static_cast<double>(width) / std::max(1, image.width);
    const int rows = std::max(1, static_cast<int>(std::lround((h - cell) / step)) + 1);
    return {width, cell + (rows - 1) * step};
}

cv::Mat fitTarget(const cv::Mat& img, cv::Size size)
{
    // escalar para cubrir size y recortar el centro (sin deformar)
    const double scale = std::max(static_cast<double>(size.width) / img.cols, static_cast<double>(size.height) / img.rows);
    const cv::Size scaled(std::max(size.width, static_cast<int>(std::ceil(img.cols * scale))),
                          std::max(size.height, static_cast<int>(std::ceil(img.rows * scale))));
    cv::Mat resized;
    cv::resize(img, resized, scaled, 0, 0, scale < 1.0 ? cv::INTER_AREA : cv::INTER_LINEAR);
    const cv::Rect roi((resized.cols - size.width) / 2, (resized.rows - size.height) / 2, size.width, size.height);
    return resized(roi).clone();
}

cv::Mat prepareTarget(const cv::Mat& img, int tileSize, int columns)
{
    return fitTarget(img, mosaicSize(img.size(), columns, tileSize, 0));
}

cv::Mat adjustColor(const cv::Mat& tile, const cv::Vec3f& tileLab, const cv::Vec3f& cellLab, double amount)
{
    cv::Mat f, lab;
    tile.convertTo(f, CV_32F, 1.0 / 255.0);
    cv::cvtColor(f, lab, cv::COLOR_BGR2Lab);
    const cv::Vec3f shift = (cellLab - tileLab) * static_cast<float>(amount);
    lab += cv::Scalar(shift[0], shift[1], shift[2]);
    cv::cvtColor(lab, f, cv::COLOR_Lab2BGR);
    cv::Mat out;
    f.convertTo(out, CV_8U, 255.0); // satura solo
    return out;
}

MosaicEngine::MosaicEngine(const TileLibrary& lib, const MosaicParams& params, cv::Size outSize)
    : m_lib(lib), m_params(params), m_size(outSize)
{
    if (lib.empty())
        throw std::runtime_error("La biblioteca está vacía");
    const int ts = lib.tileSize();
    m_cell = params.cellSize > 0 ? params.cellSize : ts;
    if (outSize.width < m_cell || outSize.height < m_cell)
        throw std::runtime_error("El resultado es más pequeño que una tesela");
    // mas de media tesela de solape no tiene sentido
    m_params.overlap = std::clamp(params.overlap, 0, m_cell / 2);
    m_xs = gridPositions(outSize.width, m_cell, m_params.overlap);
    m_ys = gridPositions(outSize.height, m_cell, m_params.overlap);
    // se describe todo al tam de la biblioteca, asi da igual a que tam se pinte
    const double s = static_cast<double>(ts) / m_cell;
    m_work = cv::Size(std::max(ts, static_cast<int>(std::lround(outSize.width * s))),
                      std::max(ts, static_cast<int>(std::lround(outSize.height * s))));
    m_index = std::make_unique<TileIndex>(lib, params.alpha, params.useFlann);
}

Selection MosaicEngine::select(const cv::Mat& img, const Selection* prev, double lambda,
                               const ProgressFn& progress, const CancelFn& cancel) const
{
    if (img.empty())
        throw std::runtime_error("No hay imagen objetivo");
    const int ts = m_lib.tileSize();
    const double s = static_cast<double>(ts) / m_cell;
    const cv::Mat work = fitTarget(img, m_work);
    const int nc = cols(), nr = rows();
    const bool history = prev && static_cast<int>(prev->tiles.size()) == nc * nr;

    Selection sel;
    sel.tiles.assign(nc * nr, -1);
    sel.cellLab.resize(nc * nr);
    sel.cost.resize(nc * nr);

    // ya puesta en las celdas cercanas (solo las anteriores: filas de arriba y a la izquierda)
    auto usedNear = [&](int r, int c, int id) {
        for (int rr = std::max(0, r - kRepeatRadius); rr <= r; ++rr)
            for (int cc = std::max(0, c - kRepeatRadius); cc <= std::min(nc - 1, c + kRepeatRadius); ++cc) {
                if (rr == r && cc >= c)
                    break;
                if (sel.tiles[rr * nc + cc] == id)
                    return true;
            }
        return false;
    };

    std::vector<Candidate> cand, ok;
    for (int r = 0; r < nr; ++r) {
        checkCancel(cancel);
        for (int c = 0; c < nc; ++c) {
            const int x = std::min(static_cast<int>(std::lround(m_xs[c] * s)), work.cols - ts);
            const int y = std::min(static_cast<int>(std::lround(m_ys[r] * s)), work.rows - ts);
            const Descriptor d = describe(work(cv::Rect(x, y, ts, ts)));
            const cv::Mat q = m_index->query(d);
            m_index->knn(q, kCandidates, cand);

            const int i = r * nc + c;
            const int before = history ? prev->tiles[i] : -1;
            // la anterior siempre entra en la competicion aunque no salga entre las mejores
            if (before >= 0 && std::none_of(cand.begin(), cand.end(), [before](const Candidate& cd) { return cd.second == before; }))
                cand.emplace_back(m_index->distance2(q, before), before);

            ok.clear();
            for (const Candidate& cd : cand)
                if (!m_params.avoidRepeats || !usedNear(r, c, cd.second))
                    ok.push_back(cd);
            std::sort(ok.begin(), ok.end());

            Candidate best = cand.front();
            if (!ok.empty()) {
                if (before >= 0) {
                    // coherencia temporal: coste + lambda si cambia; en empate se queda la anterior
                    float bestCost = std::numeric_limits<float>::max();
                    for (const Candidate& cd : ok) {
                        const float cost = cd.first + (cd.second != before ? static_cast<float>(lambda) : 0.0f);
                        if (cost < bestCost || (cost == bestCost && cd.second == before)) {
                            bestCost = cost;
                            best = cd;
                        }
                    }
                } else if (m_params.avoidRepeats) {
                    // entre las casi igual de buenas, para que no salgan patrones en zonas lisas
                    const float limit = ok[0].first * (1.0f + kTolerance) + kToleranceAbs;
                    int m = 1;
                    while (m < static_cast<int>(ok.size()) && m < kRandomPick && ok[m].first <= limit)
                        ++m;
                    best = ok[cellHash(r, c) % m];
                } else {
                    best = ok[0];
                }
            }
            sel.tiles[i] = best.second;
            sel.cost[i] = best.first;
            sel.cellLab[i] = {d[0], d[1], d[2]};
        }
        if (progress)
            progress(100 * (r + 1) / nr, "Generando mosaico: fila " + std::to_string(r + 1) + "/" + std::to_string(nr));
    }
    return sel;
}

cv::Mat MosaicEngine::compose(const Selection& sel) const
{
    const int ts = m_lib.tileSize();
    const int cell = m_cell;
    const int nc = cols(), nr = rows();
    CV_Assert(static_cast<int>(sel.tiles.size()) == nc * nr);
    const double adjust = std::clamp(m_params.colorAdjust, 0.0, 1.0);
    const int interp = cell < ts ? cv::INTER_AREA : cv::INTER_CUBIC;

    // la tesela de una celda ya ajustada y al tam final
    auto piece = [&](int i) {
        const int id = sel.tiles[i];
        cv::Mat p = m_lib.tiles[id].image;
        if (adjust > 0.0) {
            const float* tl = m_lib.descriptors.ptr<float>(id);
            p = adjustColor(p, {tl[0], tl[1], tl[2]}, sel.cellLab[i], adjust);
        }
        if (cell != ts)
            cv::resize(p, p, cv::Size(cell, cell), 0, 0, interp);
        return p;
    };
    const std::vector<int> bx = ownBounds(m_xs, cell, m_size.width);
    const std::vector<int> by = ownBounds(m_ys, cell, m_size.height);
    auto own = [&](int r, int c) { return cv::Rect(bx[c], by[r], bx[c + 1] - bx[c], by[r + 1] - by[r]); };

    // sin solape las tres mezclas dan lo mismo (la multibanda reconstruiria el corte duro)
    const Blend mode = m_params.overlap > 0 ? m_params.blend : Blend::HardCut;

    if (mode == Blend::Feather) {
        cv::Mat acc(m_size, CV_32FC3, cv::Scalar::all(0)), wsum(m_size, CV_32F, cv::Scalar(0));
        std::vector<std::vector<float>> rx(nc), ry(nr);
        for (int c = 0; c < nc; ++c)
            rx[c] = ramp(m_xs, c, cell);
        for (int r = 0; r < nr; ++r)
            ry[r] = ramp(m_ys, r, cell);
        for (int r = 0; r < nr; ++r)
            for (int c = 0; c < nc; ++c) {
                const cv::Mat wy(cell, 1, CV_32F, ry[r].data()), wx(1, cell, CV_32F, rx[c].data());
                const cv::Mat w = wy * wx;
                cv::Mat pf, w3;
                piece(r * nc + c).convertTo(pf, CV_32FC3);
                cv::merge(std::vector<cv::Mat>{w, w, w}, w3);
                const cv::Rect roi(m_xs[c], m_ys[r], cell, cell);
                acc(roi) += pf.mul(w3);
                wsum(roi) += w;
            }
        // todos los pixeles tienen algo de peso (las rampas nunca llegan a 0)
        std::vector<cv::Mat> ch;
        cv::split(acc, ch);
        for (cv::Mat& m : ch)
            cv::divide(m, cv::max(wsum, 1e-6), m);
        cv::Mat out;
        cv::merge(ch, acc);
        acc.convertTo(out, CV_8U);
        return out;
    }

    // corte duro: cada pixel de una sola tesela
    std::vector<cv::Mat> pieces(nc * nr);
    cv::Mat out(m_size, CV_8UC3);
    for (int r = 0; r < nr; ++r)
        for (int c = 0; c < nc; ++c) {
            const cv::Rect g = own(r, c);
            pieces[r * nc + c] = piece(r * nc + c);
            pieces[r * nc + c](g - cv::Point(m_xs[c], m_ys[r])).copyTo(out(g));
        }
    if (mode != Blend::MultiBand)
        return out;

    // multibanda con piramides laplacianas. las teselas de la misma paridad (fila, columna) no se
    // solapan, asi que bastan 4 capas del tamano entero. en cada capa sus teselas completas (con el
    // solape) encima del corte duro y su mascara es la zona propia: las mascaras suman 1 en todos los niveles
    // bands <= 0: niveles segun el solape (cada nivel dobla el ancho del fundido: ~log2(solape))
    const int levels = m_params.bands > 0
                           ? m_params.bands
                           : std::max(1, static_cast<int>(std::floor(std::log2(static_cast<double>(m_params.overlap)))));
    std::vector<cv::Mat> acc(levels + 1);
    for (int capa = 0; capa < 4; ++capa) {
        cv::Mat img = out.clone();
        cv::Mat mask(m_size, CV_32F, cv::Scalar(0));
        for (int r = capa / 2; r < nr; r += 2)
            for (int c = capa % 2; c < nc; c += 2) {
                pieces[r * nc + c].copyTo(img(cv::Rect(m_xs[c], m_ys[r], cell, cell)));
                mask(own(r, c)).setTo(1.0f);
            }
        std::vector<cv::Mat> g(levels + 1), gm(levels + 1);
        img.convertTo(g[0], CV_32FC3);
        gm[0] = mask;
        for (int i = 1; i <= levels; ++i) {
            cv::pyrDown(g[i - 1], g[i]);
            cv::pyrDown(gm[i - 1], gm[i]);
        }
        for (int i = 0; i <= levels; ++i) {
            cv::Mat band = g[i];
            if (i < levels) {
                cv::Mat up;
                cv::pyrUp(g[i + 1], up, g[i].size()); // con tam explicito por los impares
                band = g[i] - up;
            }
            cv::Mat m3;
            cv::merge(std::vector<cv::Mat>{gm[i], gm[i], gm[i]}, m3);
            if (acc[i].empty())
                acc[i] = cv::Mat::zeros(band.size(), CV_32FC3);
            acc[i] += band.mul(m3);
        }
    }
    // reconstruir desde el nivel mas pequeno
    cv::Mat rec = acc[levels];
    for (int i = levels - 1; i >= 0; --i) {
        cv::Mat up;
        cv::pyrUp(rec, up, acc[i].size());
        rec = up + acc[i];
    }
    rec.convertTo(out, CV_8U); // satura a 0-255
    return out;
}

std::vector<Placement> MosaicEngine::placements(const Selection& sel) const
{
    std::vector<Placement> out;
    for (int r = 0; r < rows(); ++r)
        for (int c = 0; c < cols(); ++c)
            out.push_back({m_lib.tiles[sel.tiles[r * cols() + c]].id, cv::Rect(m_xs[c], m_ys[r], m_cell, m_cell)});
    return out;
}

MosaicResult buildMosaic(const cv::Mat& target, const TileLibrary& lib, const MosaicParams& params,
                         const ProgressFn& progress, const CancelFn& cancel)
{
    if (lib.empty())
        throw std::runtime_error("La biblioteca está vacía");
    if (target.empty())
        throw std::runtime_error("No hay imagen objetivo");

    const int cell = params.cellSize > 0 ? params.cellSize : lib.tileSize();
    const MosaicEngine engine(lib, params, mosaicSize(target.size(), params.columns, cell, params.overlap));
    ProgressFn sub;
    if (progress)
        sub = [&progress](int pct, const std::string& msg) { progress(pct * 9 / 10, msg); };
    const Selection sel = engine.select(target, nullptr, 0.0, sub, cancel);
    if (progress)
        progress(92, "Juntando las teselas...");

    MosaicResult res;
    res.image = engine.compose(sel);
    res.target = fitTarget(target, engine.size());
    res.placements = engine.placements(sel);
    res.cols = engine.cols();
    res.rows = engine.rows();
    return res;
}
