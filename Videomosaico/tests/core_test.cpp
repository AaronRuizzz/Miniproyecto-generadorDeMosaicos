// Pruebas del nucleo con un video sintetico en una carpeta con Ñ
// uso: core_test [carpeta]  (si se pasa carpeta no se borra al acabar)
#include "core/Filters.h"
#include "core/ImageIO.h"
#include "core/LibraryCache.h"
#include "core/MosaicBuilder.h"
#include "core/TileExtractor.h"
#include "core/TileDescriptor.h"
#include "core/TileIndex.h"
#include "core/TileLibrary.h"
#include "core/VideoMosaic.h"

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <cmath>
#include <filesystem>
#include <iostream>
#include <set>
#include <string>

namespace fs = std::filesystem;

namespace {

bool allOk = true;

bool check(bool ok, const std::string& what)
{
    std::cout << (ok ? "[OK]    " : "[FALLO] ") << what << '\n';
    allOk &= ok;
    return ok;
}

// cada segundo es una escena distinta, menos el 5 que repite el 4
cv::Mat makeFrame(int frame, int fps)
{
    const int second = frame / fps;
    const int f = frame % fps;
    const int scene = second == 5 ? 4 : second;
    cv::Mat hsv(240, 320, CV_8UC3, cv::Scalar(scene * 18, 200, 70 + scene * 18));
    cv::Mat img;
    cv::cvtColor(hsv, img, cv::COLOR_HSV2BGR);
    if (scene % 3 == 0)
        for (int x = 0; x < img.cols; x += 8)
            cv::line(img, {x, 0}, {x, img.rows}, cv::Scalar(20, 20, 20), 2);
    cv::circle(img, {40 + f * 8, 120}, 30, cv::Scalar(240, 240, 240), cv::FILLED);
    return img;
}

cv::Mat makeTarget()
{
    cv::Mat hsv(480, 640, CV_8UC3);
    for (int y = 0; y < hsv.rows; ++y)
        for (int x = 0; x < hsv.cols; ++x)
            hsv.at<cv::Vec3b>(y, x) = cv::Vec3b(static_cast<uchar>(x * 179 / hsv.cols), 200,
                                                static_cast<uchar>(60 + y * 190 / hsv.rows));
    cv::Mat img;
    cv::cvtColor(hsv, img, cv::COLOR_HSV2BGR);
    return img;
}

} // namespace

int main(int argc, char** argv)
{
    const bool keep = argc > 1;
    const fs::path dir = keep ? fs::u8path(argv[1]) : fs::temp_directory_path() / fs::u8path(u8"vm_core_test_AÑO");
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::cout << "Carpeta de prueba: " << dir.u8string() << "\n\n";

    // --- video sintetico (se escribe en ruta ascii y se mueve a la de la Ñ)
    const int fps = 30, seconds = 10;
    const fs::path tmpVideo = fs::temp_directory_path() / "vm_core_test_tmp.avi";
    {
        cv::VideoWriter w(tmpVideo.string(), cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), fps, {320, 240});
        if (!check(w.isOpened(), "crear video sintetico"))
            return 1;
        for (int i = 0; i < fps * seconds; ++i)
            w.write(makeFrame(i, fps));
    }
    const fs::path video = dir / fs::u8path(u8"vídeo_A_Ñ.avi");
    fs::rename(tmpVideo, video);

    // --- rutas con Ñ
    {
        cv::VideoCapture direct(video.u8string(), cv::CAP_FFMPEG);
        std::cout << "        (info) VideoCapture con ruta utf8 directa: "
                  << (direct.isOpened() ? "abre" : "no abre") << '\n';
    }
    const VideoInfo info = probeVideo(video);
    check(info.ok, "probeVideo abre el video con Ñ en la ruta");
    check(std::abs(info.fps - fps) < 0.01 && info.frames == fps * seconds && info.size == cv::Size(320, 240),
          "probeVideo: fps, fotogramas y tamano correctos");

    const cv::Mat target = makeTarget();
    const fs::path targetPath = dir / fs::u8path(u8"objetivo_Ñ.png");
    check(writeImage(targetPath, target), "writeImage en ruta con Ñ");
    const cv::Mat targetBack = readImage(targetPath);
    check(!targetBack.empty() && cv::norm(target, targetBack, cv::NORM_INF) == 0, "readImage en ruta con Ñ (identica)");

    // --- recortes, bandas negras y seleccion
    auto inside = [](const std::vector<cv::Rect>& rs, cv::Size s) {
        bool ok = true;
        for (const cv::Rect& r : rs)
            ok &= r.width == r.height && (r & cv::Rect({0, 0}, s)) == r;
        return ok;
    };
    const auto wide = cropRects({0, 0, 1920, 1080});
    check(wide.size() == 9 && inside(wide, {1920, 1080}), "1920x1080: 3 recortes grandes + 6 pequenos, todos dentro");
    const auto vertical = cropRects({0, 0, 240, 320});
    check(vertical.size() == 5 && inside(vertical, {240, 320}), "video vertical: 5 recortes dentro");

    {
        std::vector<cv::Mat> frames;
        for (int i = 0; i < 4; ++i) {
            cv::Mat f(240, 320, CV_8UC3, cv::Scalar::all(0));
            f(cv::Rect(0, 30, 320, 180)).setTo(cv::Scalar(40 * i + 60, 90, 200 - 30 * i));
            frames.push_back(f);
        }
        check(contentRect(frames) == cv::Rect(0, 30, 320, 180), "detecta las bandas negras de arriba y abajo");
        const std::vector<cv::Mat> dark(3, cv::Mat(240, 320, CV_8UC3, cv::Scalar::all(5)));
        check(contentRect(dark) == cv::Rect(0, 0, 320, 240), "video casi negro: no recorta");
    }

    {
        // 3 grupos de puntos: con k=3 tiene que coger uno de cada
        cv::Mat pts(30, 2, CV_32F);
        for (int i = 0; i < 30; ++i) {
            pts.at<float>(i, 0) = (i % 3) * 10.0f + (i % 7) * 0.1f;
            pts.at<float>(i, 1) = (i % 3 == 1 ? 10.0f : 0.0f) + (i % 5) * 0.1f;
        }
        const std::vector<int> sel = farthestPoints(pts, 3);
        std::set<int> groups;
        for (int i : sel)
            groups.insert(i % 3);
        check(sel.size() == 3 && groups.size() == 3, "farthestPoints elige uno de cada grupo");
        check(farthestPoints(pts, 100).size() == 30, "farthestPoints con k > n devuelve todos");
    }

    // --- extraccion
    ExtractionParams p;
    p.tileSize = 32;
    p.maxTiles = 5000;
    p.dropDuplicates = false;
    const std::vector<Tile> all = extractTiles(video, p);
    // video corto: se miran los 300 fotogramas y salen 5 recortes de cada uno
    check(all.size() == 300 * 5, "sin descartar: 5 recortes x 300 fotogramas, salen " + std::to_string(all.size()));

    p.dropDuplicates = true;
    const std::vector<Tile> noDup = extractTiles(video, p);
    check(noDup.size() < all.size() && noDup.size() > 20, "descartando repetidas salen menos (" + std::to_string(noDup.size()) + ")");

    ExtractionParams todas = p;
    todas.maxTiles = 0;
    check(extractTiles(video, todas).size() == noDup.size(), "sin maximo (0) = todas las distintas");

    {
        // lo que planea para una peli de 2 h en 1080p
        ExtractionParams q;
        q.maxTiles = 2000;
        const ExtractionPlan peli = planExtraction({1920, 1080}, 178550, 23.976, q);
        check(peli.crops == 9 && peli.candidates == 12000 && peli.frames == 1334 && !peli.seek,
              "plan 2000 teselas: 9 recortes, 12000 candidatas, 1334 fotogramas leyendo seguido");
        q.maxTiles = 300;
        check(planExtraction({1920, 1080}, 178550, 23.976, q).seek, "plan 300 teselas: salta por el video");
        q.maxTiles = 0;
        const ExtractionPlan all = planExtraction({1920, 1080}, 178550, 23.976, q);
        check(all.candidates == 102400 && all.memoryMB < 1500, "plan todas: limitado por memoria (" +
              std::to_string(static_cast<int>(all.memoryMB)) + " MB)");
        q.maxTiles = 20000;
        q.tileSize = 128;
        check(planExtraction({1920, 1080}, 178550, 23.976, q).memoryMB > 1500, "plan enorme: avisa por memoria");
        q.maxTiles = 5000;
        q.tileSize = 32;
        const ExtractionPlan corto = planExtraction({320, 240}, 300, 30, q);
        check(corto.frames == 300 && corto.maxFromVideo == 1500, "plan video corto: mira todos y da como mucho 1500");
    }

    p.maxTiles = 60;
    std::vector<Tile> tiles = extractTiles(video, p);
    check(tiles.size() == 60, "respeta el numero de teselas pedido, salen " + std::to_string(tiles.size()));
    check(p.sampleSeconds > 0.0, "apunta cada cuanto ha muestreado");

    bool sizesOk = true, framesOk = true;
    std::set<int> secondsSeen;
    for (size_t i = 0; i < tiles.size(); ++i) {
        sizesOk &= tiles[i].image.size() == cv::Size(32, 32) && tiles[i].image.type() == CV_8UC3;
        framesOk &= i == 0 || tiles[i].sourceFrame >= tiles[i - 1].sourceFrame;
        secondsSeen.insert(tiles[i].sourceFrame / fps);
    }
    check(sizesOk, "todas las teselas son 32x32 BGR");
    check(framesOk, "teselas en el orden del video");
    check(secondsSeen.size() >= 8, "salen de todo el video (" + std::to_string(secondsSeen.size()) + " segundos distintos de 10)");

    bool cancelled = false;
    try {
        extractTiles(video, p, {}, [] { return true; });
    } catch (const Cancelled&) {
        cancelled = true;
    }
    check(cancelled, "cancelar lanza Cancelled");

    // --- biblioteca y cache
    TileLibrary lib;
    lib.tiles = tiles;
    lib.info.params = p;
    LibraryCache::fillVideoInfo(video, lib.info);
    lib.computeDescriptors();
    lib.computeStats();
    check(lib.descriptors.rows == 60 && lib.descriptors.cols == 5 && cv::checkRange(lib.descriptors),
          "descriptores 60x5 sin NaN");

    LibraryCache cache(dir / "cache");
    const fs::path stored = cache.store(video, lib);
    check(fs::exists(stored / "library.yml") && fs::exists(stored / "atlas.png"), "store crea library.yml y atlas.png");
    check(stored.filename().u8string() == "32px_60_sinrep", "nombre de carpeta por parametros: " + stored.filename().u8string());

    auto listed = cache.list(video);
    check(listed.size() == 1 && listed[0].count == 60 && listed[0].version == 2,
          "list encuentra la biblioteca (60 teselas, version 2)");

    const TileLibrary loaded = TileLibrary::load(stored);
    bool sameTiles = loaded.size() == lib.size();
    for (int i = 0; sameTiles && i < lib.size(); ++i)
        sameTiles = cv::norm(lib.tiles[i].image, loaded.tiles[i].image, cv::NORM_INF) == 0
                    && lib.tiles[i].sourceFrame == loaded.tiles[i].sourceFrame;
    check(sameTiles, "load devuelve las mismas teselas y fotogramas");
    check(cv::norm(lib.descriptors, loaded.descriptors, cv::NORM_INF) < 1e-5
              && cv::norm(lib.mean, loaded.mean, cv::NORM_INF) < 1e-5,
          "load devuelve los mismos descriptores y medias");

    TileLibrary other = lib;
    other.info.params.maxTiles = 100;
    cache.store(video, other);
    check(cache.list(video).size() == 2, "otra configuracion = otra entrada en la lista");
    LibraryCache::remove(cache.libraryDir(video, other.info.params));
    check(cache.list(video).size() == 1, "remove borra la biblioteca");

    // --- mosaico
    MosaicParams mp;
    mp.columns = 20;
    mp.alpha = 0.2;
    const MosaicResult res = buildMosaic(target, loaded, mp);
    check(res.image.size() == cv::Size(640, 480) && res.target.size() == res.image.size(),
          "mosaico de 20x15 teselas = 640x480");
    check(static_cast<int>(res.placements.size()) == res.cols * res.rows, "una colocacion por celda");

    std::set<int> used;
    bool noNeighbours = true;
    auto idAt = [&](int r, int c) { return res.placements[r * res.cols + c].tileId; };
    for (int r = 0; r < res.rows; ++r)
        for (int c = 0; c < res.cols; ++c) {
            const int id = idAt(r, c);
            used.insert(id);
            for (int dr = -1; dr <= 1; ++dr)
                for (int dc = -1; dc <= 1; ++dc) {
                    const int rr = r + dr, cc = c + dc;
                    if ((dr || dc) && rr >= 0 && rr < res.rows && cc >= 0 && cc < res.cols && idAt(rr, cc) == id)
                        noNeighbours = false;
                }
        }
    check(used.size() > 3, "usa varias teselas distintas (" + std::to_string(used.size()) + ")");
    check(noNeighbours, "no repite tesela en ninguna de las 8 vecinas");

    const MosaicResult again = buildMosaic(target, loaded, mp);
    check(cv::norm(again.image, res.image, cv::NORM_INF) == 0, "mismos parametros = mismo mosaico");

    MosaicParams mp0 = mp;
    mp0.alpha = 0.0;
    mp0.avoidRepeats = false;
    mp0.colorAdjust = 0.0;
    MosaicParams mp1 = mp0;
    mp1.alpha = 0.8;
    const MosaicResult r0 = buildMosaic(target, loaded, mp0);
    const MosaicResult r1 = buildMosaic(target, loaded, mp1);
    check(cv::norm(r0.image, r1.image, cv::NORM_INF) > 0, "cambiar el peso de la textura cambia la seleccion");

    // ajuste de color: el mosaico se parece mas al objetivo
    MosaicParams mpAdj = mp0;
    mpAdj.colorAdjust = 0.6;
    const MosaicResult rAdj = buildMosaic(target, loaded, mpAdj);
    auto cellError = [](const MosaicResult& m) {
        cv::Mat a, b;
        cv::resize(m.image, a, {m.cols, m.rows}, 0, 0, cv::INTER_AREA);
        cv::resize(m.target, b, {m.cols, m.rows}, 0, 0, cv::INTER_AREA);
        return cv::norm(a, b, cv::NORM_L2);
    };
    check(cellError(rAdj) < cellError(r0), "con ajuste de color el mosaico se acerca mas al objetivo");
    {
        const cv::Mat grey(32, 32, CV_8UC3, cv::Scalar::all(128));
        const cv::Vec3f from(53.6f, 0.0f, 0.0f), to(53.6f, 40.0f, 0.0f);
        const cv::Scalar m = cv::mean(adjustColor(grey, from, to, 1.0));
        check(m[2] > m[1] + 40 && m[2] > m[0] + 40, "adjustColor al 100% lleva un gris hacia el rojo");
        check(cv::norm(adjustColor(grey, from, to, 0.0), grey, cv::NORM_INF) <= 1, "adjustColor al 0% no cambia la tesela");
    }

    const cv::Mat tall = prepareTarget(cv::Mat(1000, 300, CV_8UC3, cv::Scalar::all(90)), 32, 10);
    check(tall.cols == 320 && tall.rows % 32 == 0, "prepareTarget con imagen vertical");

    writeImage(dir / "mosaico.png", res.image);
    writeImage(dir / "atlas.png", loaded.atlas());

    // --- filtros
    bool filtersOk = true;
    for (int f = 0; f < static_cast<int>(Filter::Count); ++f) {
        auto step = defaultFilterStep(static_cast<Filter>(f));
        if (filterDefinition(step.filter).secondImage) step.image = target;
        const cv::Mat out = applyFilter(res.image, step);
        filtersOk &= out.size() == res.image.size() && out.type() == CV_8UC3;
    }
    check(filtersOk, "todos los filtros devuelven BGR del mismo tamano");
    const cv::Mat inv2 = applyFilter(applyFilter(res.image, Filter::Invert, 1.0), Filter::Invert, 1.0);
    check(cv::norm(inv2, res.image, cv::NORM_INF) == 0, "invertir dos veces = original");

    // varios filtros a la vez
    const std::vector<FilterStep> dosInv{{Filter::Invert, 1.0}, {Filter::Invert, 1.0}};
    check(cv::norm(applyFilters(res.image, dosInv), res.image, cv::NORM_INF) == 0, "cadena invertir + invertir = original");
    const std::vector<FilterStep> cadena{{Filter::Gray, 1.0}, {Filter::Invert, 1.0}, {Filter::Gaussian, 0.3}};
    const std::vector<cv::Mat> etapas = filterStages(res.image, cadena);
    check(etapas.size() == 4 && cv::norm(etapas[3], applyFilters(res.image, cadena), cv::NORM_INF) == 0
              && cv::norm(etapas[1], applyFilter(res.image, Filter::Gray, 1.0), cv::NORM_INF) == 0,
          "filterStages: original + un paso por filtro, el ultimo = toda la cadena");
    {
        const cv::Mat bandas = splitBands(etapas);
        // centro de cada franja (lejos de las lineas de division)
        bool ok = bandas.size() == res.image.size();
        for (int i = 0; i < 4 && ok; ++i) {
            const int x0 = i * bandas.cols / 4 + 10, x1 = (i + 1) * bandas.cols / 4 - 10;
            const cv::Rect r(x0, 0, x1 - x0, bandas.rows);
            ok = cv::norm(bandas(r), etapas[i](r), cv::NORM_INF) == 0;
        }
        check(ok, "splitBands: cada franja sale de su etapa");
    }

    // tamano de cada tesela en el resultado distinto al de la biblioteca
    {
        MosaicParams pc = mp;
        pc.cellSize = 16;
        const MosaicResult peq = buildMosaic(target, loaded, pc);
        pc.cellSize = 48;
        const MosaicResult gra = buildMosaic(target, loaded, pc);
        check(peq.image.size() == cv::Size(320, 240) && peq.target.size() == peq.image.size()
                  && peq.placements[0].roi.size() == cv::Size(16, 16) && peq.cols == 20 && peq.rows == 15,
              "teselas de 16 px en el resultado: 320x240 con las mismas 20x15 celdas");
        check(gra.image.size() == cv::Size(960, 720) && gra.placements.back().roi == cv::Rect(19 * 48, 14 * 48, 48, 48),
              "teselas de 48 px en el resultado: 960x720");
        bool mismas = true;
        for (size_t i = 0; i < peq.placements.size(); ++i)
            mismas &= peq.placements[i].tileId == res.placements[i].tileId;
        check(mismas, "cambiar el tamano de pintado no cambia que tesela va en cada celda");
    }

    const cv::Mat inv = applyFilter(res.image, Filter::Invert, 1.0);
    const cv::Mat split = splitCompare(inv, res.image, 0.5);
    const cv::Rect leftPart(0, 0, 300, res.image.rows), rightPart(340, 0, 300, res.image.rows);
    check(cv::norm(split(leftPart), inv(leftPart), cv::NORM_INF) == 0
              && cv::norm(split(rightPart), res.image(rightPart), cv::NORM_INF) == 0,
          "splitCompare: izquierda con filtro, derecha original");
    writeImage(dir / "comparacion.png", split);

    // lamina con los 10 filtros a su intensidad inicial (para revisarlos a ojo)
    {
        cv::Mat small;
        cv::resize(res.image, small, {320, 240}, 0, 0, cv::INTER_AREA);
        cv::Mat lamina(((static_cast<int>(Filter::Count)+4)/5) * 240, 5 * 320, CV_8UC3, cv::Scalar::all(0));
        for (int f = 0; f < static_cast<int>(Filter::Count); ++f) {
            const auto filtro = static_cast<Filter>(f);
            auto step = defaultFilterStep(filtro);
            if (filterDefinition(filtro).secondImage) step.image = target;
            cv::Mat out = applyFilter(small, step);
            const std::string nombre = std::to_string(f) + ". " + filterDefinition(filtro).name;
            cv::putText(out, nombre, {8, 24}, cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(0, 0, 0), 3);
            cv::putText(out, nombre, {8, 24}, cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(255, 255, 255), 1);
            out.copyTo(lamina(cv::Rect((f % 5) * 320, (f / 5) * 240, 320, 240)));
        }
        writeImage(dir / "filtros.png", lamina);
    }

    // --- solapamiento y mezcla
    {
        const std::vector<int> xs = gridPositions(640, 32, 4);
        bool pasoOk = xs.front() == 0 && xs.back() == 608;
        for (size_t i = 1; i + 1 < xs.size(); ++i)
            pasoOk &= xs[i] - xs[i - 1] == 28;
        check(pasoOk, "gridPositions: avance 28 con 4 de solape y la ultima pegada al borde");
        const std::vector<int> ys = gridPositions(360, 32, 0);
        check(ys.size() == 12 && ys[10] == 320 && ys.back() == 328, "gridPositions sin solape: 360 no es multiplo de 32, la ultima se pega");
        check(mosaicSize({640, 480}, 20, 32, 4) == cv::Size(564, 424), "mosaicSize con solape: 32 + 19*28 de ancho");
    }
    {
        MosaicParams mb = mp;
        mb.overlap = 8;
        mb.colorAdjust = 0.0;
        const MosaicEngine engine(loaded, mb, mosaicSize(target.size(), 16, 32, 8));
        const Selection sel = engine.select(target);
        cv::Mat img[3];
        const Blend modos[3] = {Blend::HardCut, Blend::Feather, Blend::MultiBand};
        const char* nombres[3] = {"corte", "feather", "multibanda"};
        bool tamOk = true, sinNegro = true;
        for (int m = 0; m < 3; ++m) {
            MosaicParams pm = mb;
            pm.blend = modos[m];
            img[m] = MosaicEngine(loaded, pm, engine.size()).compose(sel);
            tamOk &= img[m].size() == engine.size() && img[m].type() == CV_8UC3;
            cv::Mat g;
            cv::cvtColor(img[m], g, cv::COLOR_BGR2GRAY);
            sinNegro &= cv::countNonZero(g < 3) < g.total() / 1000; // sin huecos
            writeImage(dir / (std::string("mezcla_") + nombres[m] + ".png"), img[m]);
        }
        check(tamOk && sinNegro, "corte duro, feathering y multibanda: mismo tamano y sin huecos negros");
        check(cv::norm(img[0], img[1], cv::NORM_INF) > 0 && cv::norm(img[1], img[2], cv::NORM_INF) > 0,
              "los tres modos dan resultados distintos con 8 px de solape");

        MosaicParams sinSolape = mb;
        sinSolape.overlap = 0;
        sinSolape.blend = Blend::HardCut;
        const cv::Size tamSinSolape = mosaicSize(target.size(), 16, 32, 0);
        const MosaicEngine corte(loaded, sinSolape, tamSinSolape);
        const Selection seleccionSinSolape = corte.select(target);
        const cv::Mat corteSinSolape = corte.compose(seleccionSinSolape);
        sinSolape.blend = Blend::Feather;
        const cv::Mat featherSinSolape = MosaicEngine(loaded, sinSolape, tamSinSolape).compose(seleccionSinSolape);
        sinSolape.blend = Blend::MultiBand;
        const cv::Mat bandasSinSolape = MosaicEngine(loaded, sinSolape, tamSinSolape).compose(seleccionSinSolape);
        check(cv::norm(corteSinSolape, featherSinSolape, cv::NORM_INF) == 0
                  && cv::norm(corteSinSolape, bandasSinSolape, cv::NORM_INF) == 0,
              "los tres modos coinciden pixel a pixel sin solape");

        // en el centro de una tesela solo hay esa tesela: corte y feathering coinciden
        const cv::Rect centro(2 * 24 + 12, 2 * 24 + 12, 8, 8);
        check(cv::norm(img[0](centro), img[1](centro), cv::NORM_INF) == 0, "feathering no toca el centro de las teselas");

        // salto entre columnas a mitad de cada solape: con feathering es mas suave
        auto salto = [&](const cv::Mat& im) {
            cv::Mat f;
            im.convertTo(f, CV_32FC3);
            double s = 0;
            int nCol = 0;
            for (int c = 1; c < engine.cols(); ++c) {
                const int x = (c * 24 + (c - 1) * 24 + 32) / 2; // limite de zonas
                s += cv::norm(f.col(x) - f.col(x - 1), cv::NORM_L1) / f.rows;
                ++nCol;
            }
            return s / nCol;
        };
        check(salto(img[1]) < salto(img[0]) && salto(img[2]) < salto(img[0]),
              "feathering y multibanda suavizan las costuras (" + std::to_string(static_cast<int>(salto(img[0]))) + " -> "
                  + std::to_string(static_cast<int>(salto(img[1]))) + " / " + std::to_string(static_cast<int>(salto(img[2]))) + ")");
    }

    // --- busqueda con FLANN frente a exhaustiva
    {
        const TileIndex todas(loaded, 0.2, false), flann(loaded, 0.2, true);
        check(flann.usesFlann() && !todas.usesFlann(), "se construye el indice FLANN");
        int iguales = 0;
        std::vector<Candidate> a, b;
        cv::RNG rng(5);
        for (int i = 0; i < 100; ++i) {
            // consultas: celdas del objetivo al azar
            const cv::Rect r(rng.uniform(0, target.cols - 32), rng.uniform(0, target.rows - 32), 32, 32);
            const cv::Mat q = todas.query(describe(target(r)));
            todas.knn(q, 5, a);
            flann.knn(q, 5, b);
            iguales += !a.empty() && !b.empty() && a[0].second == b[0].second;
        }
        check(iguales >= 95, "FLANN da el mismo vecino que la busqueda exhaustiva en " + std::to_string(iguales) + "/100");
        MosaicParams pf = mp;
        pf.useFlann = true;
        const MosaicResult rf = buildMosaic(target, loaded, pf);
        check(rf.image.size() == res.image.size() && static_cast<int>(rf.placements.size()) == rf.cols * rf.rows,
              "mosaico con FLANN");
    }

    // --- muestreo de fotogramas (t_j = t0 + j/Fout)
    {
        const std::vector<int> s = sampleFrames(30, 300, 1.0, 2.0, 10);
        check(s.size() == 20 && s.front() == 30 && s[1] == 33 && s.back() == 87, "sampleFrames: 2 s a 10 fps desde 1 s");
        check(sampleFrames(30, 300, 20.0, 2.0, 10).empty(), "sampleFrames: fragmento fuera del video = vacio");
        check(sampleFrames(30, 300, 9.5, 3.0, 10).size() == 5, "sampleFrames: se corta al final del video");
    }

    // --- como se ve B: sin bandas negras y con pixeles cuadrados
    {
        cv::Mat f(100, 200, CV_8UC3, cv::Scalar(0, 0, 0));
        f(cv::Rect(20, 0, 160, 100)).setTo(cv::Scalar(200, 150, 100));
        VideoView v;
        v.content = contentRect({f, f});
        check(v.content == cv::Rect(20, 0, 160, 100) && viewFrame(f, v).size() == cv::Size(160, 100), "B sin las bandas negras");
        v.sarNum = 8;
        v.sarDen = 9; // DVD 4:3
        check(v.size() == cv::Size(142, 100) && viewFrame(f, v).size() == v.size(), "B con pixeles 8:9: se estrecha a 142x100");
    }

    // bandas en lectura secuencial y por saltos, contra la imagen maxima completa
    for (int count : {3, 20, 160}) {
        const fs::path file = dir / ("bandas_" + std::to_string(count) + ".avi");
        {
            cv::VideoWriter writer(videoOutArg(file), cv::CAP_OPENCV_MJPEG,
                                   cv::VideoWriter::fourcc('M','J','P','G'), 10, {320, 256});
            for (int i = 0; i < count; ++i) {
                cv::Mat frame(256, 320, CV_8UC3, cv::Scalar::all(0));
                frame(cv::Rect(32, 32, 256, 192)).setTo(cv::Scalar::all(180));
                if (i % 3 == 0)
                    frame(cv::Rect(16, 16, 288, 224)).setTo(cv::Scalar::all(220));
                writer.write(frame);
            }
        }
        cv::VideoCapture cap(videoPathArg(file), cv::CAP_FFMPEG);
        cv::Mat maximum = cv::Mat::zeros(256, 320, CV_8U);
        for (int i = 0; i < 16; ++i) {
            cap.set(cv::CAP_PROP_POS_FRAMES, static_cast<int>((i + .5) * count / 16));
            cv::Mat frame, gray;
            cap.read(frame);
            cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
            cv::max(maximum, gray, maximum);
        }
        const cv::Rect expected = cv::boundingRect(maximum >= 60);
        int reports = 0, last = 0;
        const auto actual = videoContentRect(file, [&](int pct, const std::string&) {
            ++reports; last = pct;
        });
        check(actual == expected, "bandas sin acumular frames: mismo recorte con " + std::to_string(count) + " fotogramas");
        check(reports == 16 && last == 100, "progreso de las 16 muestras");
        bool cancel = false, cancelled = false;
        reports = 0;
        try {
            videoView(file, [&](int pct, const std::string&) {
                ++reports; cancel = pct >= 25;
            }, [&] { return cancel; });
        } catch (const Cancelled&) { cancelled = true; }
        check(cancelled && reports == 4, "cancelacion entre muestras de bandas negras");
    }

    // --- videomosaico: un clip con ruido y un corte de escena
    {
        const fs::path tmpB = fs::temp_directory_path() / "vm_core_test_b.avi";
        const int nB = 20;
        {
            cv::VideoWriter w(tmpB.string(), cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), 10, {320, 240});
            cv::Mat base, otra;
            cv::resize(target, base, {320, 240}, 0, 0, cv::INTER_AREA);
            cv::flip(base, otra, -1);
            cv::bitwise_not(otra, otra);
            cv::RNG rng(3);
            for (int i = 0; i < nB; ++i) {
                cv::Mat f = (i < 12 ? base : otra).clone(), ruido(f.size(), CV_16SC3);
                rng.fill(ruido, cv::RNG::NORMAL, 0, 12);
                cv::Mat f16;
                f.convertTo(f16, CV_16SC3);
                f16 += ruido;
                f16.convertTo(f, CV_8UC3);
                w.write(f);
            }
        }
        const fs::path videoB = dir / fs::u8path(u8"vídeo_B_Ñ.avi");
        fs::rename(tmpB, videoB);

        VideoParams vp;
        vp.start = 0.0;
        vp.duration = 2.0;
        vp.fps = 10;
        vp.mosaic = mp;
        vp.mosaic.columns = 20;
        vp.mosaic.cellSize = 16;
        vp.mosaic.overlap = 4;
        vp.mosaic.blend = Blend::Feather;
        const fs::path outM = dir / fs::u8path(u8"mosaico_Ñ.avi"), outT = dir / fs::u8path(u8"objetivo_Ñ.avi");

        vp.temporal = false;
        const VideoResult sin = buildVideoMosaic(videoB, loaded, vp, outM, outT);
        vp.temporal = true;
        vp.lambda = 0.05;
        const VideoResult con = buildVideoMosaic(videoB, loaded, vp, outM, outT);
        vp.lambda = 100.0;
        const VideoResult fija = buildVideoMosaic(videoB, loaded, vp, outM, outT);

        // mismo tamano que el fotomosaico de un fotograma: 20 teselas de 16 con 4 de solape
        const VideoView vista = videoView(videoB);
        check(vista.content == cv::Rect(0, 0, 320, 240) && vista.sarNum == vista.sarDen, "videoView de B: sin bandas y pixeles cuadrados");
        const cv::Size tam = mosaicSize({320, 240}, 20, 16, 4);
        check(tam == cv::Size(244, 184) && videoMosaicSize({320, 240}, vp.mosaic, 32) == tam && con.size == tam,
              "tamano del video como en Foto: 20 teselas de 16 px con 4 de solape = 244x184");
        {
            MosaicParams q;
            q.columns = 11;
            q.cellSize = 33; // 363 de ancho: impar
            check(mosaicSize({320, 240}, 11, 33, 0) == cv::Size(363, 264) && videoMosaicSize({320, 240}, q, 32) == cv::Size(362, 264),
                  "videoMosaicSize deja los lados pares (el mp4 los necesita)");
        }
        cv::VideoCapture back(videoPathArg(outM), cv::CAP_FFMPEG);
        check(back.isOpened() && static_cast<int>(back.get(cv::CAP_PROP_FRAME_COUNT)) == nB
                  && std::abs(back.get(cv::CAP_PROP_FPS) - 10.0) < 0.01 && back.get(cv::CAP_PROP_FRAME_WIDTH) == tam.width
                  && back.get(cv::CAP_PROP_FRAME_HEIGHT) == tam.height,
              "video en carpeta con Ñ: 20 fotogramas, 10 fps y su tamano al reabrirlo");
        back.release(); // abierto no se puede reemplazar en windows
        check(fs::exists(outT) && !fs::exists(dir / "vm_mosaico_tmp.avi"), "se publica el objetivo y no quedan temporales");

        int corte = -1;
        for (size_t i = 0; i < con.frames.size(); ++i)
            if (con.frames[i].cut)
                corte = static_cast<int>(i);
        check(con.cuts == 1 && corte == 12, "detecta el corte de escena en el fotograma 12 (" + std::to_string(corte) + ")");
        check(con.changedMean <= sin.changedMean, "con coherencia cambian menos teselas (" + std::to_string(sin.changedMean)
                                                     + "% -> " + std::to_string(con.changedMean) + "%)");
        bool quieta = true;
        for (size_t i = 1; i < fija.frames.size(); ++i)
            if (!fija.frames[i].cut)
                quieta &= fija.frames[i].changed == 0.0;
        check(quieta && fija.frames[12].changed > 50.0, "lambda muy alta: nada cambia salvo en el corte, donde se reinicia");

        // sin coherencia cada fotograma es justo el fotomosaico de ese fotograma de B (como en Foto)
        {
            VideoParams hp = vp;
            hp.temporal = false;
            hp.mosaic.overlap = 0;
            hp.mosaic.blend = Blend::HardCut;
            buildVideoMosaic(videoB, loaded, hp, outM, outT);
            cv::VideoCapture vb(videoPathArg(videoB), cv::CAP_FFMPEG), vm(videoPathArg(outM), cv::CAP_FFMPEG);
            double peor = 1e9, otro = 0.0;
            cv::Mat primera;
            for (int i = 0; i < nB; ++i) {
                cv::Mat fb, fm;
                vb.read(fb);
                vm.read(fm);
                const cv::Mat foto = buildMosaic(fb, loaded, hp.mosaic).image;
                if (i == 0)
                    primera = foto;
                if (foto.size() == fm.size())
                    peor = std::min(peor, cv::PSNR(foto, fm));
                else
                    peor = 0.0;
                if (i == nB - 1)
                    otro = cv::PSNR(primera, fm);
            }
            check(peor > 33.0 && otro < 25.0, "cada fotograma = su fotomosaico (peor " + std::to_string(peor)
                                                  + " dB; con otro fotograma " + std::to_string(otro) + " dB)");
        }

        bool cancelado = false;
        try {
            buildVideoMosaic(videoB, loaded, vp, dir / "cancelado.avi", dir / "cancelado_obj.avi", {}, [] { return true; });
        } catch (const Cancelled&) {
            cancelado = true;
        }
        check(cancelado && !fs::exists(dir / "cancelado.avi") && !fs::exists(dir / "vm_mosaico_tmp.avi"),
              "cancelar el video no deja ficheros a medias");

        bool fuera = false;
        vp.start = 50.0;
        try {
            buildVideoMosaic(videoB, loaded, vp, outM, outT);
        } catch (const std::runtime_error&) {
            fuera = true;
        }
        check(fuera, "fragmento fuera de B: error claro");

        // exportar con filtros
        const fs::path exp = dir / fs::u8path(u8"exportado_Ñ.avi");
        exportVideo(outM, exp, {{Filter::Invert, 1.0}});
        cv::VideoCapture a(videoPathArg(outM), cv::CAP_FFMPEG), b(videoPathArg(exp), cv::CAP_FFMPEG);
        cv::Mat fa, fb, inv;
        a.read(fa);
        b.read(fb);
        cv::bitwise_not(fa, inv);
        check(static_cast<int>(b.get(cv::CAP_PROP_FRAME_COUNT)) == nB && cv::norm(inv, fb, cv::NORM_L1) / fb.total() < 30.0,
              "exportar aplica los filtros a cada fotograma");
        const fs::path copia = dir / fs::u8path(u8"copia_Ñ.avi");
        exportVideo(outM, copia, {});
        check(fs::file_size(copia) == fs::file_size(outM), "exportar a avi sin filtros copia el video (sin recomprimir)");
        const fs::path mp4 = dir / "exportado.mp4";
        exportVideo(outM, mp4, {});
        cv::VideoCapture c(videoPathArg(mp4), cv::CAP_FFMPEG);
        check(c.isOpened() && static_cast<int>(c.get(cv::CAP_PROP_FRAME_COUNT)) == nB, "exportar tambien a mp4");
    }

    if (!keep)
        fs::remove_all(dir);

    std::cout << (allOk ? "\nTodo correcto.\n" : "\nHay fallos.\n");
    return allOk ? 0 : 1;
}
