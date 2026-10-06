#include "core/Camera.h"
#include "core/ImageIO.h"

#include <opencv2/imgproc.hpp>

#include <cmath>
#include <stdexcept>
#include <system_error>

namespace fs = std::filesystem;

namespace {

// avi MJPG: primero el de opencv y si no ffmpeg
cv::VideoWriter openAviWriter(const fs::path& p, double fps, cv::Size size)
{
    const std::string arg = videoOutArg(p);
    const int fourcc = cv::VideoWriter::fourcc('M', 'J', 'P', 'G');
    cv::VideoWriter w;
    if (fps >= 1.0)
        w.open(arg, cv::CAP_OPENCV_MJPEG, fourcc, fps, size);
    if (!w.isOpened())
        w.open(arg, cv::CAP_FFMPEG, fourcc, fps, size);
    if (!w.isOpened())
        throw std::runtime_error("No se puede crear el vídeo de la grabación");
    return w;
}

} // namespace

cv::VideoCapture openCamera()
{
    cv::VideoCapture cap;
#ifdef _WIN32
    // en nuestro opencv solo esta directshow (msmf no se compilo). CAP_ANY acababa probando ffmpeg y petaba al salir
    cap.open(0, cv::CAP_DSHOW);
    if (!cap.isOpened())
        cap.open(0, cv::CAP_MSMF);
#else
    cap.open(0, cv::CAP_ANY);
#endif
    if (!cap.isOpened())
        throw std::runtime_error("No se puede abrir la cámara");
    return cap;
}

double cameraFps(cv::VideoCapture& cap)
{
    const double fps = cap.get(cv::CAP_PROP_FPS);
    return fps >= 1.0 && fps <= 60.0 ? fps : 30.0;
}

VideoRecorder::~VideoRecorder()
{
    // sin close() no se da por buena
    if (m_writer.isOpened())
        cancel();
}

void VideoRecorder::open(const fs::path& path, double fps, cv::Size size)
{
    close();
    // se graba con nombre ascii (videowriter no entiende otros) y se renombra al cerrar
    m_tmp = path.parent_path() / "vm_grabando_tmp.avi";
    m_writer = openAviWriter(m_tmp, fps, size);
    m_path = path;
    m_fps = fps;
    m_size = size;
    m_frames = 0;
}

void VideoRecorder::push(const cv::Mat& frame, double seconds)
{
    if (!m_writer.isOpened() || frame.empty())
        return;
    cv::Mat f = frame;
    if (f.size() != m_size)
        cv::resize(frame, f, m_size, 0, 0, cv::INTER_AREA);
    // hasta el instante t tiene que haber floor(t*fps)+1 fotogramas
    const int toca = static_cast<int>(std::floor(seconds * m_fps + 1e-6)) + 1;
    while (m_frames < toca) {
        m_writer.write(f);
        ++m_frames;
    }
}

void VideoRecorder::close()
{
    if (!m_writer.isOpened())
        return;
    m_writer.release();
    std::error_code ec;
    fs::remove(m_path, ec);
    fs::rename(m_tmp, m_path, ec);
    if (ec)
        throw std::runtime_error("No se puede guardar la grabación");
}

void VideoRecorder::cancel()
{
    m_writer.release();
    std::error_code ec;
    if (!m_tmp.empty())
        fs::remove(m_tmp, ec);
    m_frames = 0;
}
