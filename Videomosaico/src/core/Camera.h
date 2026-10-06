#pragma once

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

#include <filesystem>

// abre la primera camara (directshow y si no la que haya). lanza si no se puede abrir
cv::VideoCapture openCamera();

// fps con los que grabar: los de la camara si son razonables, si no 30
double cameraFps(cv::VideoCapture& cap);

// graba lo que llega de la camara en un avi MJPG.
// la camara no da los fps exactos: se repiten o saltan fotogramas para que el video dure lo mismo que la grabacion
class VideoRecorder
{
public:
    ~VideoRecorder();

    void open(const std::filesystem::path& path, double fps, cv::Size size);
    // frame que se ve en el segundo t desde que se empezo a grabar
    void push(const cv::Mat& frame, double seconds);
    void close();  // deja el video en path
    void cancel(); // para y no deja nada

    bool isOpen() const { return m_writer.isOpened(); }
    int frames() const { return m_frames; }
    double seconds() const { return m_fps > 0.0 ? m_frames / m_fps : 0.0; }

private:
    cv::VideoWriter m_writer;
    std::filesystem::path m_path;
    std::filesystem::path m_tmp;
    double m_fps = 0.0;
    cv::Size m_size;
    int m_frames = 0;
};
