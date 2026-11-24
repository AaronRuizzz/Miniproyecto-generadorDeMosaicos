#include "core/LibraryCache.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <system_error>

namespace fs = std::filesystem;

namespace {

// hash FNV-1a de 64 bits
uint64_t fnv1a(const void* data, size_t size, uint64_t h = 1469598103934665603ULL)
{
    const auto* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

std::wstring normalizedPath(const fs::path& p)
{
    std::wstring s = fs::absolute(p).lexically_normal().wstring();
#ifdef _WIN32
    // en windows da igual mayusculas o minusculas
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
#endif
    return s;
}

std::string safeName(const fs::path& video)
{
    std::string out;
    for (char c : video.stem().u8string()) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        out += ok ? c : '_';
        if (out.size() >= 40)
            break;
    }
    return out.empty() ? "video" : out;
}

} // namespace

LibraryCache::LibraryCache(fs::path root) : m_root(std::move(root)) {}

std::string LibraryCache::paramsKey(const ExtractionParams& p)
{
    // el muestreo no va: sale solo segun el video
    const std::string count = p.maxTiles <= 0 ? "todas" : std::to_string(p.maxTiles);
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%dpx_%s_%s", p.tileSize, count.c_str(), p.dropDuplicates ? "sinrep" : "conrep");
    return buf;
}

void LibraryCache::fillVideoInfo(const fs::path& video, LibraryInfo& info)
{
    std::error_code ec;
    info.videoPath = fs::absolute(video).u8string();
    info.videoSize = std::to_string(fs::file_size(video, ec));
    info.videoTime = std::to_string(fs::last_write_time(video, ec).time_since_epoch().count());
}

fs::path LibraryCache::videoDir(const fs::path& video) const
{
    LibraryInfo info;
    fillVideoInfo(video, info);
    const std::wstring path = normalizedPath(video);
    uint64_t h = fnv1a(path.data(), path.size() * sizeof(wchar_t));
    h = fnv1a(info.videoSize.data(), info.videoSize.size(), h);
    // la fecha no va en el hash: cambia con el horario de verano y se perdia la cache
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(h));
    return m_root / (safeName(video) + "_" + hex);
}

fs::path LibraryCache::libraryDir(const fs::path& video, const ExtractionParams& p) const
{
    return videoDir(video) / paramsKey(p);
}

std::vector<LibrarySummary> LibraryCache::list(const fs::path& video) const
{
    std::vector<LibrarySummary> out;
    std::error_code ec;
    const fs::path dir = videoDir(video);
    if (!fs::is_directory(dir, ec))
        return out;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_directory() || entry.path().extension() == ".tmp")
            continue;
        LibraryInfo info;
        LibrarySummary s;
        if (!TileLibrary::readInfo(entry.path(), info, s.count))
            continue;
        s.dir = entry.path();
        s.params = info.params;
        s.version = info.version;
        out.push_back(s);
    }
    std::sort(out.begin(), out.end(), [](const LibrarySummary& a, const LibrarySummary& b) {
        if (a.params.tileSize != b.params.tileSize)
            return a.params.tileSize < b.params.tileSize;
        return a.count < b.count;
    });
    return out;
}

fs::path LibraryCache::store(const fs::path& video, const TileLibrary& lib) const
{
    const fs::path final = libraryDir(video, lib.info.params);
    fs::path tmp = final;
    tmp += ".tmp";
    fs::remove_all(tmp);
    lib.save(tmp);
    fs::remove_all(final);
    fs::rename(tmp, final);
    return final;
}

void LibraryCache::remove(const fs::path& dir)
{
    fs::remove_all(dir);
}
