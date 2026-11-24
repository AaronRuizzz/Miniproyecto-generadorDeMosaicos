#include "ui/PanelFiltros.h"
#include "ui/FilterDialog.h"
#include <QFormLayout>
#include <QVBoxLayout>

#include <QCheckBox>
#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QToolButton>
#include <QTimer>

#include <algorithm>

namespace {

constexpr int kNumColores = 8;

} // namespace

QColor PanelFiltros::color(int i)
{
    static const QColor colores[kNumColores] = {{230, 25, 75},  {60, 180, 75},  {67, 99, 216},  {245, 130, 49},
                                                {145, 30, 180}, {66, 190, 230}, {240, 50, 230}, {150, 200, 40}};
    return colores[((i % kNumColores) + kNumColores) % kNumColores];
}

PanelFiltros::PanelFiltros(const Widgets &w, QObject *parent) : QObject(parent), m_w(w)
{
    m_transicion = new QTimer(this);
    m_transicion->setInterval(30);
    m_categoria = new QComboBox(m_w.grupo);
    m_categoria->setObjectName("comboCategoria" + m_w.combo->objectName());
    m_categoria->addItems({tr("Histograma"), tr("OpenCV")});
    if (auto *form = qobject_cast<QFormLayout *>(m_w.grupo->layout()))
        form->insertRow(0, tr("Categoría:"), m_categoria);
    connect(m_categoria, &QComboBox::currentIndexChanged, this, &PanelFiltros::rellenarCatalogo);
    rellenarCatalogo();
    m_w.lista->setToolTip(tr("Se aplican de arriba abajo. Ajustar muestra los parámetros y la fórmula."));
    connect(m_w.anadir, &QPushButton::clicked, this, &PanelFiltros::anadir);
    connect(m_w.quitar, &QPushButton::clicked, this, &PanelFiltros::quitarTodos);
    connect(m_w.comparar, &QPushButton::clicked, this, &PanelFiltros::compararPedido);
    m_w.lista->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    reconstruir();
}

std::vector<FilterStep> PanelFiltros::pasos() const
{
    std::vector<FilterStep> out;
    for (const Capa &c : m_capas)
        if (c.activa)
            out.push_back(c.paso);
    return out;
}

std::vector<PanelFiltros::Info> PanelFiltros::activos() const
{
    std::vector<Info> out;
    for (int i = 0; i < static_cast<int>(m_capas.size()); ++i)
        if (m_capas[i].activa)
            out.push_back({i + 1, QString::fromUtf8(filterDefinition(m_capas[i].paso.filter).name), color(m_capas[i].color)});
    return out;
}

void PanelFiltros::setHabilitado(bool libre, bool hayBase)
{
    if (!libre) m_transicion->stop();
    m_w.anadir->setEnabled(libre && hayBase);
    m_categoria->setEnabled(libre);
    m_w.combo->setEnabled(libre);
    m_w.comparar->setEnabled(libre && hayBase);
    m_w.comparar->setToolTip(tr("Comparar imagen e histogramas antes y después"));
    m_w.quitar->setEnabled(libre && !m_capas.empty());
    m_w.lista->setEnabled(libre);
}

void PanelFiltros::anadir()
{
    Capa c;
    c.paso = defaultFilterStep(static_cast<Filter>(m_w.combo->currentData().toInt()));
    if (filterDefinition(c.paso.filter).secondImage || c.paso.filter == Filter::Custom) {
        FilterDialog dialog(c.paso, m_w.grupo);
        if (dialog.exec() != QDialog::Accepted) return;
        c.paso = dialog.resultStep();
    }
    // el primer color libre, para que no haya dos iguales
    c.color = static_cast<int>(m_capas.size()) % kNumColores;
    for (int k = 0; k < kNumColores; ++k) {
        if (std::none_of(m_capas.begin(), m_capas.end(), [k](const Capa &o) { return o.color == k; })) {
            c.color = k;
            break;
        }
    }
    m_capas.push_back(c);
    reconstruir();
    emit cambiado(false);
}

void PanelFiltros::quitarTodos()
{
    m_capas.clear();
    reconstruir();
    emit cambiado(false);
    emit quitadosTodos();
}

void PanelFiltros::quitar(int i)
{
    if (i < 0 || i >= static_cast<int>(m_capas.size()))
        return;
    m_capas.erase(m_capas.begin() + i);
    reconstruir();
    emit cambiado(false);
}

void PanelFiltros::mover(int i, int hacia)
{
    const int j = i + hacia;
    const int n = static_cast<int>(m_capas.size());
    if (i < 0 || j < 0 || i >= n || j >= n)
        return;
    std::swap(m_capas[i], m_capas[j]);
    reconstruir();
    emit cambiado(false);
}

void PanelFiltros::actualizarTitulo()
{
    int activos = 0;
    for (const Capa &c : m_capas)
        activos += c.activa;
    m_w.grupo->setTitle(m_capas.empty() ? tr("Filtros")
                        : activos == 1  ? tr("Filtros (1 activo)")
                                        : tr("Filtros (%1 activos)").arg(activos));
}

void PanelFiltros::reconstruir()
{
    m_transicion->stop();
    m_transicion->disconnect();
    QListWidget *lista = m_w.lista;
    lista->clear();
    const int n = static_cast<int>(m_capas.size());
    for (int i = 0; i < n; ++i) {
        const Capa &c = m_capas[i];
        auto *fila = new QWidget;
        auto *vertical = new QVBoxLayout(fila);
        vertical->setContentsMargins(4, 2, 2, 2);
        vertical->setSpacing(2);
        auto *h = new QHBoxLayout;
        vertical->addLayout(h);
        h->setContentsMargins(4, 2, 2, 2);
        h->setSpacing(4);

        auto *activa = new QCheckBox(fila);
        activa->setChecked(c.activa);
        activa->setToolTip(tr("Activar o desactivar este filtro"));
        // numero con el color del filtro (el mismo que sale en la comparacion paso a paso)
        auto *marca = new QLabel(QString::number(i + 1), fila);
        marca->setAlignment(Qt::AlignCenter);
        marca->setFixedSize(22, 22);
        marca->setStyleSheet(QString("background:%1; color:white; font-weight:bold; border-radius:4px;").arg(color(c.color).name()));
        auto *nombre = new QLabel(QString::fromUtf8(filterDefinition(c.paso.filter).name), fila);
        nombre->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // se recorta si no cabe
        nombre->setMinimumWidth(40);
        nombre->setToolTip(nombre->text());
        nombre->setEnabled(c.activa);
        auto *ajustar = new QToolButton(fila);
        ajustar->setText(tr("Ajustar…"));
        ajustar->setObjectName(QString("btnAjustarFiltro%1").arg(i));
        ajustar->setToolTip(QString::fromUtf8(filterDefinition(c.paso.filter).description));
        ajustar->setEnabled(c.activa);
        auto *detalle = new QLabel(fila);
        QStringList resumen;
        const auto &def = filterDefinition(c.paso.filter);
        for (size_t j=0; j<c.paso.values.size(); ++j)
            resumen << QString::fromUtf8(def.parameters[j].name) + ": " + QString::number(c.paso.values[j], 'g', 4);
        detalle->setText(resumen.isEmpty() ? QString::fromUtf8(def.description) : resumen.join(" · "));
        detalle->setToolTip(QString::fromUtf8(def.description)+"\n"+QString::fromUtf8(def.source));
        detalle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        detalle->setMinimumHeight(detalle->fontMetrics().height()+4);
        vertical->addWidget(detalle);
        auto boton = [fila](const QString &texto, const QString &ayuda) {
            auto *b = new QToolButton(fila);
            b->setText(texto);
            b->setToolTip(ayuda);
            b->setAutoRaise(true);
            b->setFixedSize(22, 22);
            return b;
        };
        QToolButton *subir = boton(QStringLiteral("▲"), tr("Subir: se aplica antes"));
        QToolButton *bajar = boton(QStringLiteral("▼"), tr("Bajar: se aplica después"));
        QToolButton *quitar = boton(QStringLiteral("×"), tr("Quitar este filtro"));
        subir->setEnabled(i > 0);
        bajar->setEnabled(i + 1 < n);

        h->addWidget(activa);
        h->addWidget(marca);
        h->addWidget(nombre, 2);
        h->addWidget(ajustar);
        if (c.paso.filter == Filter::Transition) {
            auto *play = boton(QStringLiteral("▶"), tr("Reproducir transición de A a B; vuelve al paso 0"));
            play->setObjectName("btnReproducirTransicion");
            h->addWidget(play);
            connect(play, &QToolButton::clicked, this, [this, i, fila, detalle] {
                if (!m_capas[i].activa) return;
                m_transicion->stop();
                m_transicion->disconnect();
                m_capas[i].paso.values[0] = 0;
                detalle->setText(tr("Paso i: 0 / 100"));
                emit cambiado(false);
                connect(m_transicion, &QTimer::timeout, fila, [this, i, detalle] {
                    const int paso = int(++m_capas[i].paso.values[0]);
                    detalle->setText(tr("Paso i: %1 / 100").arg(paso));
                    emit cambiado(false);
                    if (paso == 100) m_transicion->stop();
                });
                m_transicion->start();
            });
        }
        h->addWidget(subir);
        h->addWidget(bajar);
        h->addWidget(quitar);

        connect(activa, &QCheckBox::toggled, this, [this, i, nombre, ajustar](bool on) {
            m_capas[i].activa = on;
            nombre->setEnabled(on);
            ajustar->setEnabled(on);
            actualizarTitulo();
            emit cambiado(false);
        });
        connect(ajustar, &QToolButton::clicked, this, [this, i] { editar(i); }, Qt::QueuedConnection);
        // en diferido: rehacer la lista borra el boton que se ha pulsado
        connect(subir, &QToolButton::clicked, this, [this, i] { mover(i, -1); }, Qt::QueuedConnection);
        connect(bajar, &QToolButton::clicked, this, [this, i] { mover(i, +1); }, Qt::QueuedConnection);
        connect(quitar, &QToolButton::clicked, this, [this, i] { this->quitar(i); }, Qt::QueuedConnection);

        // ancho 0: la fila ocupa lo que mida la lista
        auto *item = new QListWidgetItem(lista);
        item->setSizeHint(QSize(0, fila->sizeHint().height()));
        lista->setItemWidget(item, fila);
    }
    lista->setVisible(n > 0);
    m_w.vacio->setVisible(n == 0);
    // la lista crece con los filtros (hasta 5 filas, luego scroll)
    if (n > 0)
        lista->setFixedHeight(lista->sizeHintForRow(0) * std::min(n, 5) + 2 * lista->frameWidth() + 6);
    actualizarTitulo();
}

void PanelFiltros::rellenarCatalogo()
{
    m_w.combo->clear();
    const bool histograma = m_categoria->currentIndex() == 0;
    for (int i=0; i<static_cast<int>(Filter::Count); ++i) {
        const auto &d=filterDefinition(static_cast<Filter>(i));
        if (d.histogram != histograma) continue;
        m_w.combo->addItem(QString::fromUtf8(d.name),i);
        m_w.combo->setItemData(m_w.combo->count()-1,QString::fromUtf8(d.description),Qt::ToolTipRole);
    }
}

void PanelFiltros::editar(int i)
{
    m_transicion->stop();
    if (i<0 || i>=static_cast<int>(m_capas.size())) return;
    FilterDialog dialog(m_capas[i].paso,m_w.grupo);
    if (dialog.exec()!=QDialog::Accepted) return;
    m_capas[i].paso=dialog.resultStep();
    reconstruir();
    emit cambiado(false);
}
