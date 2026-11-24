#pragma once

#include "core/Filters.h"

#include <QColor>
#include <QObject>
#include <QString>

#include <vector>

class QComboBox;
class QGroupBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTimer;

// panel de filtros de una pestaña: lista de filtros (capas) con su color, intensidad y orden
class PanelFiltros : public QObject
{
    Q_OBJECT

public:
    struct Widgets {
        QGroupBox *grupo = nullptr;
        QComboBox *combo = nullptr;
        QPushButton *anadir = nullptr;
        QLabel *vacio = nullptr;
        QListWidget *lista = nullptr;
        QPushButton *comparar = nullptr;
        QPushButton *quitar = nullptr;
    };

    // lo que se necesita para rotular la comparacion paso a paso
    struct Info {
        int numero = 0;
        QString nombre;
        QColor color;
    };

    PanelFiltros(const Widgets &w, QObject *parent);

    std::vector<FilterStep> pasos() const; // los activos, en orden
    std::vector<Info> activos() const;
    bool vacio() const { return m_capas.empty(); }

    void setHabilitado(bool libre, bool hayBase);
    void quitarTodos();

    static QColor color(int i);

signals:
    // hay que recalcular (mientras se arrastra una barra solo la vista previa)
    void cambiado(bool soloVistaPrevia);
    void compararPedido();
    void quitadosTodos();

private:
    struct Capa {
        FilterStep paso;
        bool activa = true;
        int color = 0;       // indice de la paleta
    };

    void rellenarCatalogo();
    void editar(int i);
    void anadir();
    void quitar(int i);
    void mover(int i, int hacia);
    void reconstruir();
    void actualizarTitulo();

    Widgets m_w;
    QComboBox *m_categoria = nullptr;
    QTimer *m_transicion = nullptr;
    std::vector<Capa> m_capas;
};
