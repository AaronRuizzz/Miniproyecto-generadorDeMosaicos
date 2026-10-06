#include "core/ImageIO.h"

#include <opencv2/imgcodecs.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

std::vector<uchar> readBytes(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return {};
    return std::vector<uchar>(std::istreambuf_iterator<char>(in), {});
}

bool writeBytes(const fs::path& path, const char* data, size_t size)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    out.write(data, static_cast<std::streamsize>(size));
    return static_cast<bool>(out);
}

} // namespace

cv::Mat readImage(const fs::path& path)
{
    const std::vector<uchar> bytes = readBytes(path);
    if (bytes.empty())
        return {};
    return cv::imdecode(bytes, cv::IMREAD_COLOR);
}

bool writeImage(const fs::path& path, const cv::Mat& img)
{
    if (img.empty())
        return false;
    std::string ext = path.extension().string();
    if (ext.empty())
        ext = ".png";
    std::vector<uchar> buf;
    try {
        if (!cv::imencode(ext, img, buf))
            return false;
    } catch (const cv::Exception&) {
        return false;
    }
    return writeBytes(path, reinterpret_cast<const char*>(buf.data()), buf.size());
}

std::string readTextFile(const fs::path& path)
{
    const std::vector<uchar> bytes = readBytes(path);
    return std::string(bytes.begin(), bytes.end());
}

bool writeTextFile(const fs::path& path, const std::string& text)
{
    return writeBytes(path, text.data(), text.size());
}

std::string videoPathArg(const fs::path& path)
{
#ifdef _WIN32
    const std::wstring wide = path.wstring();
    auto isAscii = [](const std::wstring& s) {
        return std::all_of(s.begin(), s.end(), [](wchar_t c) { return c < 128; });
    };
    if (!isAscii(wide)) {
        // la ruta corta 8.3 es ascii y vale para cualquier backend
        const DWORD n = GetShortPathNameW(wide.c_str(), nullptr, 0);
        if (n > 0) {
            std::wstring shortPath(n, L'\0');
            const DWORD len = GetShortPathNameW(wide.c_str(), shortPath.data(), n);
            shortPath.resize(len);
            if (len > 0 && isAscii(shortPath))
                return fs::path(shortPath).string();
        }
    }
#endif
    return path.u8string();
}

std::string videoOutArg(const fs::path& path)
{
    // el fichero aun no existe: ruta corta de la carpeta + nombre (que ponemos en ascii)
    const fs::path dir = path.parent_path().empty() ? fs::path(".") : path.parent_path();
    return videoPathArg(dir) + "/" + path.filename().u8string();
}
