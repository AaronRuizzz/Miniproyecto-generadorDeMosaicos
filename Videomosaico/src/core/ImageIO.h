#pragma once

#include <opencv2/core.hpp>

#include <filesystem>
#include <string>

// imread/imwrite no van con rutas con tildes o Ñ en Windows,
// asi que leemos/escribimos los bytes nosotros y usamos imdecode/imencode
cv::Mat readImage(const std::filesystem::path& path);
bool writeImage(const std::filesystem::path& path, const cv::Mat& img);

std::string readTextFile(const std::filesystem::path& path);
bool writeTextFile(const std::filesystem::path& path, const std::string& text);

// ruta que entiende VideoCapture (en Windows la ruta corta si hay caracteres raros)
std::string videoPathArg(const std::filesystem::path& path);

// igual para VideoWriter: el fichero no existe todavia, su nombre tiene que ser ascii
std::string videoOutArg(const std::filesystem::path& path);
