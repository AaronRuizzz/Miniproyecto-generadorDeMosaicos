#pragma once

#include <opencv2/core.hpp>

#include <functional>
#include <stdexcept>
#include <string>

// una tesela sacada del video A
struct Tile {
    int id = 0;
    cv::Mat image;          // BGR, tam x tam
    int sourceFrame = 0;
    double timestamp = 0.0; // aprox (frame / fps)
};

// que tesela se ha puesto y donde
struct Placement {
    int tileId = 0;
    cv::Rect roi;
};

// callbacks para el progreso y para cancelar desde la interfaz
using ProgressFn = std::function<void(int percent, const std::string& msg)>;
using CancelFn = std::function<bool()>;

struct Cancelled : std::runtime_error {
    Cancelled() : std::runtime_error("Cancelado") {}
};

inline void checkCancel(const CancelFn& cancel)
{
    if (cancel && cancel())
        throw Cancelled();
}
