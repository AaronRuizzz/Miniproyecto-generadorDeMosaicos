#include "core/VideoMosaic.h"
#include "core/ImageIO.h"
#include "core/TileExtractor.h"

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <deque>
#include <memory>
#include <numeric>
#include <system_error>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

double ms(Clock::time_point a, Clock::time_point b)
{
    return std::chrono::duration<double, std::milli>(b - a).count();
}

cv::Mat thumbnail(const cv::Mat& bgr)
{
    cv::Mat g, small, f;
    cv::cvtColor(bgr, g, cv::COLOR_BGR2GRAY);
    cv::resize(g, small, cv::Size(64, 36), 0, 0, cv::INTER_AREA);
    small.convertTo(f, CV_32F, 1.0 / 255.0);
    return f;
}

// fichero temporal al lado del final (nombre ascii para VideoWriter)
fs::path tempNear(const fs::path& final, const char* tag)
{
    return final.parent_path() / (std::string("vm_") + tag + "_tmp" + final.extension().string());
}

void removeQuiet(const fs::path& p)
{
    std::error_code ec;
    fs::remove(p, ec);
}

void publish(const fs::path& tmp, const fs::path& final)
{
    std::error_code ec;
    fs::remove(final, ec);
    fs::rename(tmp, final, ec);
    if (ec) {
        // otra unidad: copiar y borrar
        fs::copy_file(tmp, final, fs::copy_options::overwrite_existing);
        removeQuiet(tmp);
    }
}

int fourccFor(const fs::path& p)
{
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    return ext == ".mp4" ? cv::VideoWriter::fourcc('m', 'p', '4', 'v') : cv::VideoWriter::fourcc('M', 'J', 'P', 'G');
}

cv::VideoWriter openWriter(const fs::path& p, double fps, cv::Size size)
{
    const std::string arg = videoOutArg(p);
    const int fourcc = fourccFor(p);
    cv::VideoWriter w;
    // el mjpeg de opencv deja mas calidad que el de ffmpeg (39 dB frente a 35 en un mosaico)
    if (fourcc == cv::VideoWriter::fourcc('M', 'J', 'P', 'G') && fps >= 1.0)
        w.open(arg, cv::CAP_OPENCV_MJPEG, fourcc, fps, size);
    if (!w.isOpened())
        w.open(arg, cv::CAP_FFMPEG, fourcc, fps, size);
    if (!w.isOpened())
        throw std::runtime_error("No se puede crear el vídeo de salida");
    return w;
}

// cuanto falta, con la media de los ultimos fotogramas
std::string remaining(const std::deque<double>& last, int left)
{
    if (last.empty() || left <= 0)
        return {};
    const double avg = std::accumulate(last.begin(), last.end(), 0.0) / last.size();
    return " · quedan ~" + std::to_string(static_cast<int>(std::ceil(avg * left / 1000.0))) + " s (estimado)";
}

} // namespace

cv::Size VideoView::size() const
{
    return {std::max(1, static_cast<int>(std::lround(content.width * sar()))), content.height};
}

VideoView videoView(const fs::path& video, const ProgressFn& progress, const CancelFn& cancel)
{
    VideoView v;
    cv::VideoCapture cap(videoPathArg(video), cv::CAP_FFMPEG);
    if (!cap.isOpened())
        return v;
    const cv::Rect full(0, 0, static_cast<int>(cap.get(cv::CAP_PROP_FRAME_WIDTH)), static_cast<int>(cap.get(cv::CAP_PROP_FRAME_HEIGHT)));
    const int num = static_cast<int>(cap.get(cv::CAP_PROP_SAR_NUM)), den = static_cast<int>(cap.get(cv::CAP_PROP_SAR_DEN));
    if (num > 0 && den > 0 && num <= 4 * den && den <= 4 * num) {
        v.sarNum = num;
        v.sarDen = den;
    }
    cap.release();
    v.content = videoContentRect(video, progress, cancel);
    if (v.content.empty())
        v.content = full;
    return v;
}

cv::Mat viewFrame(const cv::Mat& frame, const VideoView& view)
{
    cv::Mat out = frame;
    const cv::Rect r = view.content & cv::Rect(0, 0, frame.cols, frame.rows);
    if (!r.empty() && r.size() != frame.size())
        out = frame(r);
    if (view.sarNum != view.sarDen) {
        cv::Mat cuadrado;
        const cv::Size s(std::max(1, static_cast<int>(std::lround(out.cols * view.sar()))), out.rows);
        cv::resize(out, cuadrado, s, 0, 0, view.sar() < 1.0 ? cv::INTER_AREA : cv::INTER_LINEAR);
        return cuadrado;
    }
    return out;
}

cv::Size videoMosaicSize(cv::Size source, const MosaicParams& p, int tileSize)
{
    const int cell = p.cellSize > 0 ? p.cellSize : tileSize;
    const cv::Size s = mosaicSize(source, p.columns, cell, std::clamp(p.overlap, 0, cell / 2));
    // lados pares (el mp4 los necesita); quitando 1 px la ultima tesela se pega al borde
    auto par = [cell](int v) { return v % 2 == 0 ? v : (v - 1 >= cell ? v - 1 : v + 1); };
    return {par(s.width), par(s.height)};
}

std::vector<int> sampleFrames(double fpsIn, int totalFrames, double start, double duration, double fpsOut)
{
    std::vector<int> out;
    if (fpsIn <= 0.0 || fpsOut <= 0.0 || duration <= 0.0)
        return out;
    start = std::max(0.0, start);
    for (int j = 0;; ++j) {
        const double t = start + j / fpsOut;
        if (t >= start + duration - 1e-9)
            break;
        const int idx = static_cast<int>(std::lround(t * fpsIn));
        if (totalFrames > 0 && idx >= totalFrames)
            break; // no prometemos fotogramas que no hay
        out.push_back(idx);
    }
    return out;
}

double frameDifference(const cv::Mat& a, const cv::Mat& b)
{
    cv::Mat d;
    cv::absdiff(thumbnail(a), thumbnail(b), d);
    return cv::mean(d)[0];
}

VideoResult buildVideoMosaic(const fs::path& videoB, const TileLibrary& lib, const VideoParams& params,
                             const fs::path& outMosaic, const fs::path& outTarget,
                             const ProgressFn& progress, const CancelFn& cancel)
{
    if (lib.empty())
        throw std::runtime_error("La biblioteca está vacía");
    cv::VideoCapture cap(videoPathArg(videoB), cv::CAP_FFMPEG);
    if (!cap.isOpened())
        throw std::runtime_error("No se puede abrir el vídeo B");
    const double fpsIn = cap.get(cv::CAP_PROP_FPS);
    const int total = static_cast<int>(cap.get(cv::CAP_PROP_FRAME_COUNT));
    if (!(fpsIn > 0.0 && fpsIn < 1000.0))
        throw std::runtime_error("El vídeo B no tiene unos FPS válidos");

    VideoResult res;
    res.inputFps = fpsIn;
    res.fps = std::min(params.fps, fpsIn); // no inventamos fotogramas
    const std::vector<int> wanted = sampleFrames(fpsIn, total, params.start, params.duration, res.fps);
    if (wanted.empty())
        throw std::runtime_error("El fragmento pedido está fuera del vídeo B");

    const VideoView view = videoView(videoB, {}, cancel);
    std::unique_ptr<MosaicEngine> engine; // se hace con el primer fotograma (tamano como en Foto)
    const fs::path tmpMosaic = tempNear(outMosaic, "mosaico"), tmpTarget = tempNear(outTarget, "objetivo");
    cv::VideoWriter wm, wt;
    try {
        // saltamos al principio del fragmento y de ahi en adelante se lee en orden
        int next = 0;
        if (wanted.front() > 0 && cap.set(cv::CAP_PROP_POS_FRAMES, wanted.front()))
            next = wanted.front();
        cv::Mat frame, lastThumbSrc;
        Selection prev;
        bool hasPrev = false;
        std::deque<double> lastTimes;
        const int n = static_cast<int>(wanted.size());

        for (int j = 0; j < n; ++j) {
            checkCancel(cancel);
            const auto t0 = Clock::now();
            const int idx = wanted[j];
            if (idx >= next || frame.empty()) {
                bool ok = true;
                while (next < idx && (ok = cap.grab()))
                    ++next;
                if (!ok || !cap.read(frame) || frame.empty())
                    break; // B se acaba antes de lo que decia
                ++next;
            }
            const cv::Mat src = viewFrame(frame, view);
            if (!engine) {
                res.size = videoMosaicSize(src.size(), params.mosaic, lib.tileSize());
                engine = std::make_unique<MosaicEngine>(lib, params.mosaic, res.size);
                res.cols = engine->cols();
                res.rows = engine->rows();
                wm = openWriter(tmpMosaic, res.fps, res.size);
                wt = openWriter(tmpTarget, res.fps, res.size);
            }

            FrameInfo info;
            info.sourceFrame = idx;
            info.time = idx / fpsIn;
            const cv::Mat target = fitTarget(src, res.size);
            if (!lastThumbSrc.empty())
                info.cut = frameDifference(lastThumbSrc, target) > params.cutThreshold;
            lastThumbSrc = target;

            // con corte (y reinicio) se elige como si fuera el primero
            const bool useHistory = params.temporal && hasPrev && !(params.resetOnCuts && info.cut);
            const auto t1 = Clock::now();
            const Selection sel = engine->select(src, useHistory ? &prev : nullptr, params.lambda, {}, cancel);
            const auto t2 = Clock::now();
            const cv::Mat img = engine->compose(sel);
            const auto t3 = Clock::now();
            wm.write(img);
            wt.write(target);
            const auto t4 = Clock::now();

            info.msSelect = ms(t1, t2);
            info.msCompose = ms(t2, t3);
            info.msWrite = ms(t3, t4);
            double dist = 0.0;
            for (float c : sel.cost)
                dist += std::sqrt(std::max(0.0f, c));
            info.distance = dist / sel.cost.size();
            if (hasPrev) {
                int changed = 0;
                for (size_t i = 0; i < sel.tiles.size(); ++i)
                    changed += sel.tiles[i] != prev.tiles[i];
                info.changed = 100.0 * changed / sel.tiles.size();
            }
            res.frames.push_back(info);
            prev = sel;
            hasPrev = true;

            lastTimes.push_back(ms(t0, Clock::now()));
            if (lastTimes.size() > 8)
                lastTimes.pop_front();
            if (progress)
                progress(100 * (j + 1) / n, "Procesando B: fotograma " + std::to_string(j + 1) + "/" + std::to_string(n)
                                                + remaining(lastTimes, n - j - 1));
        }
        wm.release();
        wt.release();
        if (res.frames.empty())
            throw std::runtime_error("No se ha podido leer ningún fotograma del fragmento de B");
        publish(tmpMosaic, outMosaic);
        publish(tmpTarget, outTarget);
    } catch (...) {
        // cancelado o error: fuera los temporales, no queda nada a medias
        wm.release();
        wt.release();
        removeQuiet(tmpMosaic);
        removeQuiet(tmpTarget);
        throw;
    }

    // resumen
    res.firstTime = res.frames.front().time;
    res.lastTime = res.frames.back().time;
    double changed = 0.0, dist = 0.0, spent = 0.0;
    int counted = 0;
    for (size_t i = 0; i < res.frames.size(); ++i) {
        const FrameInfo& f = res.frames[i];
        res.cuts += f.cut;
        dist += f.distance;
        spent += f.msSelect + f.msCompose + f.msWrite;
        if (i > 0 && !f.cut) {
            changed += f.changed;
            ++counted;
        }
    }
    res.changedMean = counted > 0 ? changed / counted : 0.0;
    res.distanceMean = dist / res.frames.size();
    res.msPerFrame = spent / res.frames.size();
    return res;
}

void exportVideo(const fs::path& in, const fs::path& out, const std::vector<FilterStep>& filters,
                 const ProgressFn& progress, const CancelFn& cancel)
{
    cv::VideoCapture cap(videoPathArg(in), cv::CAP_FFMPEG);
    if (!cap.isOpened())
        throw std::runtime_error("No se puede abrir el vídeo generado");
    const double fps = cap.get(cv::CAP_PROP_FPS);
    const cv::Size size(static_cast<int>(cap.get(cv::CAP_PROP_FRAME_WIDTH)), static_cast<int>(cap.get(cv::CAP_PROP_FRAME_HEIGHT)));
    const int total = static_cast<int>(cap.get(cv::CAP_PROP_FRAME_COUNT));

    const fs::path tmp = tempNear(out, "export");
    // avi sin filtros: ya esta en MJPG, se copia sin volver a comprimir
    if (filters.empty() && fourccFor(out) == fourccFor(in)) {
        try {
            fs::copy_file(in, tmp, fs::copy_options::overwrite_existing);
            publish(tmp, out);
        } catch (...) {
            removeQuiet(tmp);
            throw;
        }
        return;
    }
    cv::VideoWriter w;
    try {
        w = openWriter(tmp, fps, size);
        cv::Mat frame;
        for (int i = 0; cap.read(frame); ++i) {
            checkCancel(cancel);
            w.write(filters.empty() ? frame : applyFilters(frame, filters));
            if (progress && total > 0)
                progress(std::min(99, 100 * (i + 1) / total),
                         "Exportando: fotograma " + std::to_string(i + 1) + "/" + std::to_string(total));
        }
        w.release();
        publish(tmp, out);
    } catch (...) {
        w.release();
        removeQuiet(tmp);
        throw;
    }
}
