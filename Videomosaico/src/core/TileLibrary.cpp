#include "core/TileLibrary.h"
#include "core/ImageIO.h"
#include "core/TileDescriptor.h"

#include <algorithm>
#include <cmath>

namespace fs = std::filesystem;

namespace {

const char* kInfoFile = "library.yml";
const char* kAtlasFile = "atlas.png";

int atlasCols(int n)
{
    return std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(n)))));
}

void readParams(const cv::FileNode& node, ExtractionParams& p)
{
    p.tileSize = static_cast<int>(node["tileSize"]);
    p.sampleSeconds = static_cast<double>(node["sampleSeconds"]);
    p.maxTiles = static_cast<int>(node["maxTiles"]);
    p.dropDuplicates = static_cast<int>(node["dropDuplicates"]) != 0;
    p.dupThreshold = static_cast<double>(node["dupThreshold"]);
}

void readHeader(const cv::FileStorage& fsIn, LibraryInfo& info, int& count)
{
    info.version = static_cast<int>(fsIn["version"]);
    info.videoPath = static_cast<std::string>(fsIn["videoPath"]);
    info.videoSize = static_cast<std::string>(fsIn["videoSize"]);
    info.videoTime = static_cast<std::string>(fsIn["videoTime"]);
    readParams(fsIn["params"], info.params);
    count = static_cast<int>(fsIn["count"]);
}

} // namespace

void TileLibrary::computeDescriptors(const ProgressFn& progress, const CancelFn& cancel)
{
    descriptors.create(size(), kDescSize, CV_32F);
    for (int i = 0; i < size(); ++i) {
        checkCancel(cancel);
        const Descriptor d = describe(tiles[i].image);
        for (int j = 0; j < kDescSize; ++j)
            descriptors.at<float>(i, j) = d[j];
        if (progress && i % 50 == 0)
            progress(100 * i / size(), "Calculando descriptores: " + std::to_string(i) + "/" + std::to_string(size()));
    }
}

void TileLibrary::computeStats()
{
    mean.create(1, kDescSize, CV_32F);
    stddev.create(1, kDescSize, CV_32F);
    for (int j = 0; j < kDescSize; ++j) {
        cv::Scalar m, s;
        cv::meanStdDev(descriptors.col(j), m, s);
        mean.at<float>(j) = static_cast<float>(m[0]);
        // si una componente casi no varia no la amplificamos
        stddev.at<float>(j) = s[0] < 1e-6 ? 1.0f : static_cast<float>(s[0]);
    }
}

cv::Mat TileLibrary::normalize(const cv::Mat& desc) const
{
    cv::Mat z(desc.size(), CV_32F);
    for (int i = 0; i < desc.rows; ++i)
        for (int j = 0; j < kDescSize; ++j)
            z.at<float>(i, j) = (desc.at<float>(i, j) - mean.at<float>(j)) / stddev.at<float>(j);
    return z;
}

cv::Mat TileLibrary::atlas() const
{
    if (empty())
        return {};
    const int ts = tileSize();
    const int cols = atlasCols(size());
    const int rows = (size() + cols - 1) / cols;
    cv::Mat out(rows * ts, cols * ts, CV_8UC3, cv::Scalar::all(0));
    for (int i = 0; i < size(); ++i)
        tiles[i].image.copyTo(out(cv::Rect((i % cols) * ts, (i / cols) * ts, ts, ts)));
    return out;
}

void TileLibrary::save(const fs::path& dir) const
{
    fs::create_directories(dir);

    cv::FileStorage out(".yml", cv::FileStorage::WRITE | cv::FileStorage::MEMORY);
    out << "version" << info.version;
    out << "videoPath" << info.videoPath;
    out << "videoSize" << info.videoSize;
    out << "videoTime" << info.videoTime;
    out << "params" << "{"
        << "tileSize" << info.params.tileSize
        << "sampleSeconds" << info.params.sampleSeconds
        << "maxTiles" << info.params.maxTiles
        << "dropDuplicates" << static_cast<int>(info.params.dropDuplicates)
        << "dupThreshold" << info.params.dupThreshold
        << "}";
    out << "count" << size();

    std::vector<int> frames;
    std::vector<double> times;
    for (const Tile& t : tiles) {
        frames.push_back(t.sourceFrame);
        times.push_back(t.timestamp);
    }
    out << "sourceFrames" << frames;
    out << "timestamps" << times;
    out << "descriptors" << descriptors;
    out << "mean" << mean;
    out << "stddev" << stddev;

    if (!writeTextFile(dir / kInfoFile, out.releaseAndGetString()))
        throw std::runtime_error("No se puede guardar la biblioteca");
    if (!writeImage(dir / kAtlasFile, atlas()))
        throw std::runtime_error("No se puede guardar la hoja de teselas");
}

bool TileLibrary::readInfo(const fs::path& dir, LibraryInfo& info, int& count)
{
    const std::string text = readTextFile(dir / kInfoFile);
    if (text.empty())
        return false;
    try {
        cv::FileStorage in(text, cv::FileStorage::READ | cv::FileStorage::MEMORY);
        if (!in.isOpened())
            return false;
        readHeader(in, info, count);
        return count > 0 && info.params.tileSize > 0;
    } catch (const cv::Exception&) {
        return false;
    }
}

TileLibrary TileLibrary::load(const fs::path& dir)
{
    const std::string text = readTextFile(dir / kInfoFile);
    if (text.empty())
        throw std::runtime_error("No se encuentra library.yml");

    TileLibrary lib;
    int count = 0;
    std::vector<int> frames;
    std::vector<double> times;
    {
        cv::FileStorage in(text, cv::FileStorage::READ | cv::FileStorage::MEMORY);
        readHeader(in, lib.info, count);
        in["sourceFrames"] >> frames;
        in["timestamps"] >> times;
        in["descriptors"] >> lib.descriptors;
        in["mean"] >> lib.mean;
        in["stddev"] >> lib.stddev;
    }

    const cv::Mat atlasImg = readImage(dir / kAtlasFile);
    const int ts = lib.tileSize();
    const int cols = atlasCols(count);
    if (atlasImg.empty() || count <= 0 || ts <= 0 || lib.descriptors.rows != count
        || static_cast<int>(frames.size()) != count || atlasImg.cols != cols * ts)
        throw std::runtime_error("La biblioteca guardada está incompleta");

    for (int i = 0; i < count; ++i) {
        Tile t;
        t.id = i;
        t.image = atlasImg(cv::Rect((i % cols) * ts, (i / cols) * ts, ts, ts)).clone();
        t.sourceFrame = frames[i];
        t.timestamp = i < static_cast<int>(times.size()) ? times[i] : 0.0;
        lib.tiles.push_back(t);
    }
    return lib;
}
