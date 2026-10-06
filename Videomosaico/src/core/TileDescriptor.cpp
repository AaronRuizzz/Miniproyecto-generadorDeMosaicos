#include "core/TileDescriptor.h"

#include <opencv2/imgproc.hpp>

Descriptor describe(const cv::Mat& bgr)
{
    // Lab en float (no mezclar con el Lab de 8 bits)
    cv::Mat f;
    bgr.convertTo(f, CV_32F, 1.0 / 255.0);
    cv::Mat lab;
    cv::cvtColor(f, lab, cv::COLOR_BGR2Lab);
    const cv::Scalar m = cv::mean(lab);

    // textura: cuanto borde hay
    cv::Mat gray, gx, gy, mag;
    cv::cvtColor(f, gray, cv::COLOR_BGR2GRAY);
    cv::Sobel(gray, gx, CV_32F, 1, 0, 3);
    cv::Sobel(gray, gy, CV_32F, 0, 1, 3);
    cv::magnitude(gx, gy, mag);
    cv::Scalar gMean, gStd;
    cv::meanStdDev(mag, gMean, gStd);

    return Descriptor(static_cast<float>(m[0]), static_cast<float>(m[1]), static_cast<float>(m[2]),
                      static_cast<float>(gMean[0]), static_cast<float>(gStd[0]));
}
