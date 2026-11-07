#include "core/Filters.h"
#include <stdexcept>

const FilterDefinition &filterDefinition(Filter filter)
{
    static const FilterParameter mezcla{"Mezcla (%)", 0, 100, 100, 1, 0};
    static const std::vector<FilterDefinition> definitions{
        {"Invertir colores", true, "R = 255 - A", "Tema 2, pág. 6", {mezcla}},
        {"Escala de grises", true, "Conversión BGR a gris.", "Tema 2, anexo A.2", {mezcla}},
        {"Contraste", true, "R = b·A + 128·(1-b)", "Tema 2, pág. 26 (transformación lineal)", {{"Factor b", 0, 4, 1.5, .1, 2}}},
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
        {"Máscara difusa (alfa)", true, "R = A·(255-N)/255 + B·N/255. Carga N en gris; sin máscara se usa alfa constante. B y N se adaptan a A.", "Tema 2, §2.4", {{"Alfa sin máscara (%)", 0, 100, 50, 1, 0}}, true}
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
    return step;
}
