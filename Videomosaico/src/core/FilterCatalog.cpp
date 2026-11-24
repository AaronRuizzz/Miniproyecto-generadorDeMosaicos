#include "core/Filters.h"
#include <stdexcept>

const FilterDefinition &filterDefinition(Filter filter)
{
    static const FilterParameter mezcla{"Mezcla (%)", 0, 100, 100, 1, 0};
    static const FilterParameter ancho{"Ancho (impar)", 1, 31, 3, 2, 0};
    static const FilterParameter alto{"Alto (impar)", 1, 31, 3, 2, 0};
    static const FilterParameter iter{"Iteraciones", 1, 10, 1, 1, 0};
    static const FilterParameter forma{"Forma: 0 rect., 1 cruz, 2 elipse, 3 diagonal", 0, 3, 0, 1, 0};
    static const std::vector<FilterDefinition> definitions{
        {"Invertir colores", true, "R = 255 - A", "Tema 2, pág. 6", {mezcla}},
        {"Escala de grises", true, "Conversión BGR a gris.", "Tema 2, anexo A.2", {mezcla}},
        {"Contraste", true, "R = b·A + 128·(1-b)", "Tema 2, pág. 26 (transformación lineal)", {{"Factor b", 0, 4, 1.5, .1, 2}}},
        {"Gaussiano", false, "GaussianBlur; sigma 0 se deduce del tamaño de la máscara.", "Filtros OpenCV, pág. 5", {ancho, alto, {"Sigma X", 0, 20, 0, .1, 2}, {"Sigma Y", 0, 20, 0, .1, 2}}},
        {"Mediana", false, "medianBlur: elimina ruido de sal y pimienta.", "Filtros OpenCV, pág. 12", {{"Tamaño (impar)", 3, 31, 3, 2, 0}}},
        {"Sobel (magnitud)", false, "sqrt(dx² + dy²) en float; conversión final con escala 0,3.", "Filtros OpenCV, pág. 6", {{"Escala", 0, 2, .3, .05, 2}}},
        {"Perfilado laplaciano", false, "R = A - c·Laplacian(A). Laplaciana con signo; c = 0,5 por defecto.", "Filtros OpenCV, pág. 7", {{"Coeficiente c", 0, 2, .5, .1, 2}}},
        {"Canny", false, "Canny sobre gris de 8 bits; umbrales 60 y 100 como en el ejemplo.", "Filtros OpenCV, pág. 8", {{"Umbral bajo", 0, 1000, 60, 1, 0}, {"Umbral alto", 0, 1000, 100, 1, 0}}},
        {"Binarización", true, "Si v < umbral: 0; en otro caso: 255. Se aplica sobre gris.", "Tema 2, pág. 40", {{"Umbral", 0, 255, 128, 1, 0}}},
        {"Ecualización (LUT)", true, "LUT del histograma gris acumulado: f[0]=0, f[255]=255. Misma curva en R, G y B.", "Tema 2, pág. 36", {mezcla}},
        {"Sumar constante", true, "R = A + a (saturado a 255)", "Tema 2, págs. 17–20", {{"Constante a", 0, 255, 30, 1, 0}}},
        {"Restar constante", true, "R = A - a (saturado a 0)", "Tema 2, pág. 21", {{"Constante a", 0, 255, 30, 1, 0}}},
        {"Multiplicar", true, "R = b·A", "Tema 2, pág. 22", {{"Factor b", 0, 8, 1.5, .1, 2}}},
        {"Dividir", true, "R = A / b; b debe ser positivo.", "Tema 2, pág. 23", {{"Divisor b", .01, 8, 2, .1, 2}}},
        {"Transformación lineal", true, "R = b·A + a", "Tema 2, pág. 26", {{"Factor b", -4, 4, 1, .1, 2}, {"Constante a", -255, 255, 0, 1, 0}}},
        {"Gamma", true, "f(v) = 255·(v/255)^(1/gamma)", "Tema 2, pág. 32", {{"Gamma", .05, 5, 2, .05, 2}}},
        {"Parábola", true, "f(v) = c1·v² + c2·v + c3; por defecto v²/255.", "Tema 2, pág. 31", {{"c1", -.1, .1, 1.0/255, .001, 8}, {"c2", -5, 5, 0, .1, 2}, {"c3", -255, 255, 0, 1, 0}}},
        {"Raíz", true, "f(v) = c1·sqrt(v) + c2; por defecto sqrt(255·v).", "Tema 2, pág. 31", {{"c1", -32, 32, 15.9687194227, .1, 8}, {"c2", -255, 255, 0, 1, 0}}},
        {"Estiramiento", true, "f(v) = (v-m)·255/(M-m), extremos del histograma gris. Misma curva en RGB; imagen constante sin cambios.", "Tema 2, págs. 27–28", {}},
        {"Estiramiento por percentiles", true, "Extremos del histograma gris por percentiles; misma curva en RGB. Si coinciden, no cambia.", "Tema 2, pág. 29", {{"Percentil inferior (%)", 0, 99, 5, 1, 0}, {"Percentil superior (%)", 1, 100, 95, 1, 0}}},
        {"Suma de imágenes", true, "R = A + B (con saturación). B se adapta al tamaño de A.", "Tema 2, §2.4", {}, true},
        {"Media de imágenes", true, "R = (A + B)/2. B se adapta al tamaño de A.", "Tema 2, §2.4", {}, true},
        {"Diferencia absoluta", true, "R = abs(A - B). B se adapta al tamaño de A.", "Tema 2, §2.4", {}, true},
        {"Máscara difusa (alfa)", true, "R = A·(255-N)/255 + B·N/255. Carga N en gris; sin máscara se usa alfa constante. B y N se adaptan a A.", "Tema 2, §2.4", {{"Alfa sin máscara (%)", 0, 100, 50, 1, 0}}, true},
        {"Media (blur)", false, "Media de la vecindad con blur.", "Filtros OpenCV, pág. 4", {ancho, alto}},
        {"Scharr (magnitud)", false, "sqrt(dx² + dy²), derivadas Scharr en float.", "Filtros OpenCV, págs. 3 y 6", {{"Escala", 0, 2, .3, .05, 2}}},
        {"Bajorrelieve Sobel", false, "Sobel en X, tamaño 3, escala 1 y delta 128.", "Filtros OpenCV, pág. 6", {}},
        {"Perfilado (filter2D)", false, "Máscara [-1 -1 -1; -1 9 -1; -1 -1 -1].", "Filtros OpenCV, págs. 9–10", {}},
        {"Derivada diagonal", false, "Máscara [-2 -1 0; -1 0 1; 0 1 2], delta 128.", "Filtros OpenCV, págs. 9–10", {}},
        {"Máscara personalizada", false, "filter2D con matriz float. Una fila por línea, coeficientes separados por espacios. Se satura al convertir a 8 bits.", "Filtros OpenCV, págs. 9–10", {{"Delta", -255, 255, 0, 1, 0}}},
        {"Mínimo local", false, "erode con máscara de unos y BORDER_REPLICATE.", "Filtros OpenCV, pág. 11", {ancho, alto}},
        {"Máximo local", false, "dilate con máscara de unos y BORDER_REPLICATE.", "Filtros OpenCV, pág. 11", {ancho, alto}},
        {"Erosión", false, "erode: reduce regiones claras. Rectángulo 3×3 por defecto.", "Filtros OpenCV, págs. 12–13", {ancho, alto, iter, forma}},
        {"Dilatación", false, "dilate: expande regiones claras. Rectángulo 3×3 por defecto.", "Filtros OpenCV, pág. 13", {ancho, alto, iter, forma}},
        {"Apertura", false, "Erosión seguida de dilatación (morphologyEx).", "Filtros OpenCV, pág. 14", {ancho, alto, iter, forma}},
        {"Cierre", false, "Dilatación seguida de erosión (morphologyEx).", "Filtros OpenCV, pág. 14", {ancho, alto, iter, forma}},
        {"Gradiente morfológico", false, "Dilatación - erosión (MORPH_GRADIENT).", "Filtros OpenCV, pág. 14", {ancho, alto, iter, forma}},
        {"Top hat", false, "Imagen - apertura (MORPH_TOPHAT).", "Filtros OpenCV, pág. 14", {ancho, alto, iter, forma}},
        {"Black hat", false, "Cierre - imagen (MORPH_BLACKHAT).", "Filtros OpenCV, pág. 14", {ancho, alto, iter, forma}},
        {"Estiramiento local", false, "255·(A-min)/(max-min), vecindad 2·radio+1. En zonas constantes devuelve 0.", "Filtros OpenCV, pág. 15", {{"Radio", 1, 30, 3, 1, 0}}},
        {"Transición direccional", false, "Paso i: blur(A,4i+1) y blur(B,4(99-i)+1), mezcla i/100. Paso 100 añadido para terminar en B.", "Filtros OpenCV, pág. 16", {{"Paso i", 0, 100, 50, 1, 0}}, true}
    };
    const auto i = static_cast<size_t>(filter);
    if (i >= definitions.size())
        throw std::invalid_argument("Filtro desconocido");
    return definitions[i];
}

FilterStep defaultFilterStep(Filter filter)
{
    FilterStep step;
    step.filter = filter;
    for (const auto &p : filterDefinition(filter).parameters)
        step.values.push_back(p.value);
    if (filter == Filter::Custom) {
        step.kernel = cv::Mat::zeros(3, 3, CV_32F);
        step.kernel.at<float>(1, 1) = 1.f;
    }
    return step;
}
