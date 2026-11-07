#pragma once

#include <opencv2/core.hpp>
#include <array>
#include <vector>

enum class Filter {
    Invert, Gray, Contrast, Threshold, Equalize,
    Add, Subtract, Multiply, Divide, Linear, Gamma, Parabola, Root, Stretch, PercentileStretch,
    AddImages, AverageImages, Difference, Alpha, Count
};

struct FilterParameter {
    const char *name;
    double minimum, maximum, value, step;
    int decimals;
};

struct FilterDefinition {
    const char *name;
    bool histogram;
    const char *description;
    const char *source;
    std::vector<FilterParameter> parameters;
    bool secondImage = false;
};

const FilterDefinition &filterDefinition(Filter filter);

struct FilterStep {
    Filter filter = Filter::Invert;
    std::vector<double> values;
    cv::Mat image, mask;
};

FilterStep defaultFilterStep(Filter filter);
void validateFilterStep(const FilterStep &step);
cv::Mat applyFilter(const cv::Mat &bgr, const FilterStep &step);
cv::Mat applyFilters(const cv::Mat &bgr, const std::vector<FilterStep> &steps);
cv::Mat splitCompare(const cv::Mat &filtered, const cv::Mat &original, double fraction);

// gris, rojo, verde y azul; 256 niveles, frecuencias sin normalizar
using ImageHistograms = std::array<std::array<double, 256>, 4>;
ImageHistograms imageHistograms(const cv::Mat &bgr);

struct FilterComparison {
    cv::Mat before, after, bands, fullResult;
    ImageHistograms beforeHistogram{}, afterHistogram{};
    size_t pixels=0;
};

// cachedResult, si existe, es la salida de esta misma cadena
FilterComparison compareFilters(const cv::Mat &base, const std::vector<FilterStep> &steps,
                                bool bands, int maxSide=2400, const cv::Mat &cachedResult={});
