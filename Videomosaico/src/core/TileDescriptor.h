#pragma once

#include <opencv2/core.hpp>

// [media L, media a, media b, media gradiente, desv gradiente]
constexpr int kDescSize = 5;
using Descriptor = cv::Vec<float, kDescSize>;

// se usa igual para las teselas y para las celdas del objetivo
Descriptor describe(const cv::Mat& bgr);
