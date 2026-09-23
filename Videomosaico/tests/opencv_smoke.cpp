// Prueba rapida de que OpenCV lee y escribe imagenes y videos
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <cmath>
#include <iostream>
#include <string>

namespace {

bool check(bool ok, const std::string& what)
{
    std::cout << (ok ? "[OK]    " : "[FALLO] ") << what << '\n';
    return ok;
}

cv::Mat makeTestImage(int width, int height, int shift)
{
    cv::Mat img(height, width, CV_8UC3);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            img.at<cv::Vec3b>(y, x) = cv::Vec3b(
                static_cast<uchar>((x + shift) % 256),
                static_cast<uchar>(y % 256),
                static_cast<uchar>((x + y) % 256));
    cv::putText(img, "Videomosaico", {20, height / 2}, cv::FONT_HERSHEY_SIMPLEX,
                1.0, cv::Scalar(255, 255, 255), 2);
    return img;
}

bool testVideo(const std::string& path, int fourcc, const cv::Size& size, double fps, int frames)
{
    cv::VideoWriter writer(path, fourcc, fps, size);
    if (!check(writer.isOpened(), "VideoWriter abre " + path))
        return false;
    for (int i = 0; i < frames; ++i)
        writer.write(makeTestImage(size.width, size.height, i * 10));
    writer.release();

    cv::VideoCapture cap(path);
    if (!check(cap.isOpened(), "VideoCapture abre " + path))
        return false;

    int read = 0;
    cv::Mat frame;
    while (cap.read(frame))
        ++read;

    const cv::Size readSize(static_cast<int>(cap.get(cv::CAP_PROP_FRAME_WIDTH)),
                            static_cast<int>(cap.get(cv::CAP_PROP_FRAME_HEIGHT)));
    const double readFps = cap.get(cv::CAP_PROP_FPS);
    std::cout << "        backend=" << cap.getBackendName() << " fotogramas=" << read
              << " tamano=" << readSize << " fps=" << readFps << '\n';

    return check(read == frames && readSize == size && std::abs(readFps - fps) < 0.01,
                 "vídeo releído con fotogramas, tamaño y FPS correctos");
}

} // namespace

int main(int argc, char** argv)
{
    const std::string outDir = argc > 1 ? std::string(argv[1]) + "/" : std::string();
    std::cout << "OpenCV " << CV_VERSION << '\n';

    bool ok = true;

    const cv::Mat img = makeTestImage(640, 360, 0);
    const std::string pngPath = outDir + "smoke.png";
    ok &= check(cv::imwrite(pngPath, img), "imwrite " + pngPath);
    const cv::Mat back = cv::imread(pngPath);
    ok &= check(!back.empty(), "imread " + pngPath);
    ok &= check(!back.empty() && cv::norm(img, back, cv::NORM_INF) == 0,
                "la imagen releída es idéntica (PNG sin pérdida)");

    ok &= testVideo(outDir + "smoke_mjpg.avi", cv::VideoWriter::fourcc('M', 'J', 'P', 'G'),
                    {640, 360}, 10.0, 30);
    ok &= testVideo(outDir + "smoke_mp4v.mp4", cv::VideoWriter::fourcc('m', 'p', '4', 'v'),
                    {640, 360}, 10.0, 30);

    std::cout << (ok ? "\nTodo correcto.\n" : "\nHay fallos.\n");
    return ok ? 0 : 1;
}
