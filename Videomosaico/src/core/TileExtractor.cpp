#include "core/TileExtractor.h"
#include "core/ImageIO.h"
#include "core/TileDescriptor.h"

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace fs = std::filesystem;

namespace {

constexpr int kPoolFactor = 6;                          // candidatas por cada tesela final
constexpr double kPoolBytes = 300.0 * 1024.0 * 1024.0;  // memoria max para las candidatas
constexpr double kSeekStep = 150.0;                     // con pasos mas grandes sale mejor saltar que leer todo
constexpr int kPreviewFrames = 16;                      // fotogramas para buscar bandas negras

bool validFps(double fps)
{
    return fps > 0.0 && fps < 1000.0;
}

double meanAbsDiff(const cv::Mat& a, const cv::Mat& b)
{
    cv::Mat diff;
    cv::absdiff(a, b, diff);
    const cv::Scalar m = cv::mean(diff);
    return (m[0] + m[1] + m[2]) / 3.0;
}

struct Candidate {
    cv::Mat image;
    int frame = 0;
    double time = 0.0;
};

// solo guardamos los maximos por fila y columna
struct ContentBounds {
    cv::Size size;
    cv::Mat rowMax, colMax;

    void add(const cv::Mat& frame)
    {
        if (frame.empty())
            return;
        if (size.empty()) {
            size = frame.size();
            rowMax = cv::Mat::zeros(size.height, 1, CV_8U);
            colMax = cv::Mat::zeros(1, size.width, CV_8U);
        }
        if (frame.size() != size)
            return;
        for (int y = 0; y < size.height; y += 128) {
            cv::Mat gray, rows, cols;
            const int end = std::min(y + 128, size.height);
            cv::cvtColor(frame.rowRange(y, end), gray, cv::COLOR_BGR2GRAY);
            cv::reduce(gray, rows, 1, cv::REDUCE_MAX);
            cv::reduce(gray, cols, 0, cv::REDUCE_MAX);
            cv::Mat target = rowMax.rowRange(y, end);
            cv::max(target, rows, target);
            cv::max(colMax, cols, colMax);
        }
    }

    cv::Rect rect() const
    {
        if (size.empty())
            return {};
        const cv::Rect full({0, 0}, size);
        // banda = fila/columna sin ningun pixel claro en ninguno de los fotogramas
        // (60 y no 40: los bordes de los DVD tienen ruido de hasta ~50)
        const uchar dark = 60;
        int top = 0, bottom = size.height, left = 0, right = size.width;
        while (top < bottom && rowMax.at<uchar>(top) < dark)
            ++top;
        while (bottom > top && rowMax.at<uchar>(bottom - 1) < dark)
            --bottom;
        while (left < right && colMax.at<uchar>(left) < dark)
            ++left;
        while (right > left && colMax.at<uchar>(right - 1) < dark)
            --right;
        const cv::Rect r(left, top, right - left, bottom - top);
        // si se come casi todo (video muy oscuro) mejor no recortar
        return r.area() < 0.4 * full.area() ? full : r;
    }
};

cv::Rect previewContent(const fs::path& video, int total,
                        const ProgressFn& progress, const CancelFn& cancel)
{
    ContentBounds bounds;
    if (total <= 0)
        return {};
    checkCancel(cancel);
    cv::VideoCapture cap(videoPathArg(video), cv::CAP_FFMPEG, {cv::CAP_PROP_N_THREADS, 2});
    cv::Mat frame;
    int next = 0;
    const bool sequential = total <= kPreviewFrames * 8;
    for (int i = 0; i < kPreviewFrames && cap.isOpened(); ++i) {
        checkCancel(cancel);
        const int idx = static_cast<int>((i + 0.5) * total / kPreviewFrames);
        bool decoded = false;
        if (sequential) {
            // en clips cortos los saltos vuelven a decodificar los mismos fotogramas
            bool grabbed = true;
            while (next <= idx && grabbed) {
                checkCancel(cancel);
                grabbed = cap.grab();
                ++next;
            }
            decoded = grabbed && cap.retrieve(frame);
        } else {
            decoded = cap.set(cv::CAP_PROP_POS_FRAMES, idx) && cap.read(frame);
        }
        if (decoded && !frame.empty())
            bounds.add(frame);
        if (progress)
            progress(100 * (i + 1) / kPreviewFrames, "Buscando bandas negras...");
    }
    checkCancel(cancel);
    return bounds.rect();
}

} // namespace

VideoInfo probeVideo(const fs::path& video)
{
    VideoInfo info;
    cv::VideoCapture cap(videoPathArg(video), cv::CAP_FFMPEG);
    if (!cap.isOpened())
        return info;
    info.ok = true;
    info.fps = cap.get(cv::CAP_PROP_FPS);
    info.frames = static_cast<int>(cap.get(cv::CAP_PROP_FRAME_COUNT));
    info.size = {static_cast<int>(cap.get(cv::CAP_PROP_FRAME_WIDTH)),
                 static_cast<int>(cap.get(cv::CAP_PROP_FRAME_HEIGHT))};
    if (validFps(info.fps) && info.frames > 0)
        info.duration = info.frames / info.fps;
    return info;
}

cv::Mat makeTileImage(const cv::Mat& frame, int tileSize)
{
    const int s = std::min(frame.cols, frame.rows);
    const cv::Rect roi((frame.cols - s) / 2, (frame.rows - s) / 2, s, s);
    cv::Mat tile;
    cv::resize(frame(roi), tile, cv::Size(tileSize, tileSize), 0, 0, cv::INTER_AREA);
    return tile;
}

std::vector<cv::Rect> cropRects(const cv::Rect& area)
{
    std::vector<cv::Rect> out;
    const bool wide = area.width >= area.height;
    const int longSide = wide ? area.width : area.height;
    const int s = std::min(area.width, area.height);
    if (s <= 0)
        return out;

    // devuelve el rect en coordenadas del fotograma (a = eje largo, b = eje corto)
    auto rect = [&](int a, int b, int side) {
        return wide ? cv::Rect(area.x + a, area.y + b, side, side) : cv::Rect(area.x + b, area.y + a, side, side);
    };

    // grandes: si es panoramico izquierda, centro y derecha
    const int nBig = longSide >= 1.5 * s ? 3 : 1;
    for (int i = 0; i < nBig; ++i) {
        const int a = nBig == 1 ? (longSide - s) / 2 : i * (longSide - s) / (nBig - 1);
        out.push_back(rect(a, 0, s));
    }

    // pequenos: rejilla de lado s/2, sale mas variedad de color
    const int h = s / 2;
    if (h >= 8) {
        const int na = longSide / h;
        const int offset = (longSide - na * h) / 2;
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < na; ++i)
                out.push_back(rect(offset + i * h, j * h + (s - 2 * h) / 2, h));
    }
    return out;
}

cv::Rect contentRect(const std::vector<cv::Mat>& frames)
{
    ContentBounds bounds;
    for (const cv::Mat& frame : frames)
        bounds.add(frame);
    return bounds.rect();
}

cv::Rect videoContentRect(const fs::path& video, const ProgressFn& progress, const CancelFn& cancel)
{
    checkCancel(cancel);
    cv::VideoCapture cap(videoPathArg(video), cv::CAP_FFMPEG, {cv::CAP_PROP_N_THREADS, 2});
    if (!cap.isOpened())
        return {};
    const int total = static_cast<int>(cap.get(cv::CAP_PROP_FRAME_COUNT));
    cap.release();
    return previewContent(video, total, progress, cancel);
}

std::vector<int> farthestPoints(const cv::Mat& points, int k, const CancelFn& cancel)
{
    CV_Assert(points.type() == CV_32F);
    const int n = points.rows, dims = points.cols;
    k = std::min(k, n);
    std::vector<int> out;
    if (k <= 0)
        return out;

    auto dist2 = [&](int i, const float* q) {
        const float* p = points.ptr<float>(i);
        float s = 0.0f;
        for (int j = 0; j < dims; ++j)
            s += (p[j] - q[j]) * (p[j] - q[j]);
        return s;
    };

    // empezamos por la mas normal (la mas cercana a la media)
    cv::Mat mean;
    cv::reduce(points, mean, 0, cv::REDUCE_AVG);
    int first = 0;
    float bestD = std::numeric_limits<float>::max();
    for (int i = 0; i < n; ++i) {
        const float d = dist2(i, mean.ptr<float>(0));
        if (d < bestD) {
            bestD = d;
            first = i;
        }
    }

    std::vector<float> minDist(n);
    auto add = [&](int idx) {
        out.push_back(idx);
        const float* q = points.ptr<float>(idx);
        for (int i = 0; i < n; ++i)
            minDist[i] = std::min(minDist[i], dist2(i, q));
        minDist[idx] = -1.0f; // ya elegida
    };
    std::fill(minDist.begin(), minDist.end(), std::numeric_limits<float>::max());
    add(first);

    // cada vez la que mas lejos queda de todas las elegidas
    while (static_cast<int>(out.size()) < k) {
        if (out.size() % 64 == 0)
            checkCancel(cancel);
        add(static_cast<int>(std::max_element(minDist.begin(), minDist.end()) - minDist.begin()));
    }
    return out;
}

ExtractionPlan planExtraction(cv::Size frameSize, int totalFrames, double fps, const ExtractionParams& params)
{
    ExtractionPlan plan;
    const double tileBytes = 3.0 * params.tileSize * params.tileSize;
    plan.crops = std::max(1, static_cast<int>(cropRects(cv::Rect({0, 0}, frameSize)).size()));

    // todas: las que quepan en la memoria reservada; si no, 6 candidatas por tesela pedida
    const int byMemory = std::max(1, static_cast<int>(kPoolBytes / tileBytes));
    plan.candidates = params.maxTiles <= 0
                          ? byMemory
                          : std::max(params.maxTiles, std::min(kPoolFactor * params.maxTiles, byMemory));
    const int framesWanted = (plan.candidates + plan.crops - 1) / plan.crops;
    if (totalFrames > 0) {
        plan.step = std::max(1.0, static_cast<double>(totalFrames) / framesWanted);
        plan.frames = std::min(framesWanted, totalFrames);
        plan.seek = plan.step >= kSeekStep;
        plan.maxFromVideo = static_cast<int>(std::min<long long>(1LL * totalFrames * plan.crops, 1 << 30));
    } else {
        // sin numero de fotogramas: una por segundo desde el principio
        plan.step = validFps(fps) ? std::max(1.0, std::round(fps)) : 30.0;
        plan.frames = framesWanted;
    }

    // cuentas aprox: candidatas + teselas finales + atlas, mas lo que usa el decodificador
    const int looked = std::min(plan.candidates, plan.frames * plan.crops);
    const int finalTiles = params.maxTiles <= 0 ? looked : std::min(params.maxTiles, looked);
    plan.memoryMB = 150.0 + (looked + 2.0 * finalTiles) * tileBytes / (1024.0 * 1024.0);
    plan.diskMB = finalTiles * tileBytes * 0.6 / (1024.0 * 1024.0); // el png comprime ~40%
    return plan;
}

std::vector<Tile> extractTiles(const fs::path& video, ExtractionParams& params,
                               const ProgressFn& progress, const CancelFn& cancel)
{
    cv::VideoCapture cap(videoPathArg(video), cv::CAP_FFMPEG);
    if (!cap.isOpened())
        throw std::runtime_error("No se puede abrir el vídeo A");

    const double fps = cap.get(cv::CAP_PROP_FPS);
    const bool fpsOk = validFps(fps);
    const int total = static_cast<int>(cap.get(cv::CAP_PROP_FRAME_COUNT));
    const int ts = params.tileSize;

    if (progress)
        progress(0, "Buscando bandas negras...");
    cv::Rect area = previewContent(video, total, {}, cancel);
    if (area.empty())
        area = cv::Rect(0, 0, static_cast<int>(cap.get(cv::CAP_PROP_FRAME_WIDTH)),
                        static_cast<int>(cap.get(cv::CAP_PROP_FRAME_HEIGHT)));

    // cuantas candidatas y cuantos fotogramas mirar (repartidos por todo el video)
    const ExtractionPlan plan = planExtraction(area.size(), total, fps, params);
    const int poolMax = plan.candidates;
    const double step = plan.step;
    const int frameCount = plan.frames;
    const bool keepAll = params.maxTiles <= 0;
    params.sampleSeconds = fpsOk ? step / fps : 0.0;

    std::vector<Candidate> pool;
    std::vector<cv::Mat> lastThumb;
    std::vector<cv::Rect> crops;
    cv::Size frameSize;
    int lastPercent = -1;

    auto addFrame = [&](const cv::Mat& frame, int idx) {
        if (crops.empty()) {
            if (area.empty() || (area & cv::Rect({0, 0}, frame.size())) != area)
                area = cv::Rect({0, 0}, frame.size());
            crops = cropRects(area);
            lastThumb.assign(crops.size(), cv::Mat());
            frameSize = frame.size();
        }
        if (frame.size() != frameSize) // cambia de resolucion a mitad: lo saltamos
            return;
        for (size_t k = 0; k < crops.size(); ++k) {
            Candidate c;
            cv::resize(frame(crops[k]), c.image, cv::Size(ts, ts), 0, 0, cv::INTER_AREA);
            if (params.dropDuplicates) {
                // se compara con la ultima aceptada del mismo recorte
                cv::Mat thumb;
                cv::resize(c.image, thumb, cv::Size(16, 16), 0, 0, cv::INTER_AREA);
                if (!lastThumb[k].empty() && meanAbsDiff(thumb, lastThumb[k]) < params.dupThreshold)
                    continue;
                lastThumb[k] = thumb;
            }
            c.frame = idx;
            c.time = fpsOk ? idx / fps : cap.get(cv::CAP_PROP_POS_MSEC) / 1000.0;
            pool.push_back(c);
        }
    };
    auto report = [&](int done) {
        if (!progress)
            return;
        const int percent = std::min(90, 90 * done / std::max(1, frameCount));
        if (percent != lastPercent) {
            lastPercent = percent;
            progress(percent, "Leyendo el vídeo A: " + std::to_string(pool.size()) + " candidatas");
        }
    };
    auto sampleIndex = [&](int i) { return static_cast<int>(i * step + step / 2.0); };

    cv::Mat frame;
    bool sequential = !plan.seek;
    if (!sequential) {
        // pasos grandes: saltamos directamente a cada fotograma
        int fails = 0;
        for (int i = 0; i < frameCount; ++i) {
            checkCancel(cancel);
            const int idx = sampleIndex(i);
            if (cap.set(cv::CAP_PROP_POS_FRAMES, idx) && cap.read(frame) && !frame.empty())
                addFrame(frame, idx);
            else
                ++fails;
            report(i + 1);
        }
        // si no deja saltar lo leemos entero
        if (pool.empty() && fails > 0) {
            sequential = true;
            cap.open(videoPathArg(video), cv::CAP_FFMPEG);
        }
    }
    if (sequential) {
        int i = 0, next = sampleIndex(0);
        for (int idx = 0; i < frameCount && static_cast<int>(pool.size()) < poolMax; ++idx) {
            checkCancel(cancel);
            if (!cap.grab())
                break;
            if (idx < next)
                continue;
            if (cap.retrieve(frame) && !frame.empty())
                addFrame(frame, idx);
            next = sampleIndex(++i);
            report(i);
        }
    }

    // nos quedamos con las mas variadas en el mismo espacio que usa el mosaico (alfa 0.2)
    std::vector<int> chosen;
    if (keepAll || static_cast<int>(pool.size()) <= params.maxTiles) {
        for (int i = 0; i < static_cast<int>(pool.size()); ++i)
            chosen.push_back(i);
    } else {
        if (progress)
            progress(92, "Eligiendo las teselas más variadas de " + std::to_string(pool.size()));
        cv::Mat desc(static_cast<int>(pool.size()), kDescSize, CV_32F);
        for (int i = 0; i < desc.rows; ++i) {
            if (i % 256 == 0)
                checkCancel(cancel);
            const Descriptor d = describe(pool[i].image);
            for (int j = 0; j < kDescSize; ++j)
                desc.at<float>(i, j) = d[j];
        }
        const float wColor = std::sqrt(0.8f / 3.0f), wTex = std::sqrt(0.2f / 2.0f);
        for (int j = 0; j < kDescSize; ++j) {
            cv::Scalar m, s;
            cv::meanStdDev(desc.col(j), m, s);
            const float w = (j < 3 ? wColor : wTex) / static_cast<float>(std::max(s[0], 1e-6));
            for (int i = 0; i < desc.rows; ++i)
                desc.at<float>(i, j) = (desc.at<float>(i, j) - static_cast<float>(m[0])) * w;
        }
        chosen = farthestPoints(desc, params.maxTiles, cancel);
        std::sort(chosen.begin(), chosen.end()); // orden del video
    }

    std::vector<Tile> tiles;
    for (int i : chosen) {
        Tile t;
        t.id = static_cast<int>(tiles.size());
        t.image = pool[i].image;
        t.sourceFrame = pool[i].frame;
        t.timestamp = pool[i].time;
        tiles.push_back(t);
    }
    return tiles;
}
