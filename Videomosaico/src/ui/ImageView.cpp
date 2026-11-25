#include "ui/ImageView.h"

#include <QEvent>
#include <QFontMetrics>
#include <QGraphicsPixmapItem>
#include <QGraphicsRectItem>
#include <QGraphicsSimpleTextItem>
#include <QPen>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QPixmap>
#include <QWheelEvent>

#include <opencv2/imgproc.hpp>

QImage toQImage(const cv::Mat& bgr)
{
    if (bgr.empty())
        return {};
    const QImage view(bgr.data, bgr.cols, bgr.rows, static_cast<qsizetype>(bgr.step), QImage::Format_BGR888);
    return view.copy();
}

ImageView::ImageView(QGraphicsView* view)
    : QObject(view), m_view(view), m_scene(new QGraphicsScene(this)), m_item(new QGraphicsPixmapItem)
{
    m_scene->addItem(m_item);
    m_view->setScene(m_scene);
    m_view->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    m_view->setBackgroundBrush(QColor(40, 40, 40));
    m_view->viewport()->installEventFilter(this);
}

void ImageView::setImage(const cv::Mat& bgr)
{
    const QPixmap pix = QPixmap::fromImage(toQImage(bgr));
    const bool sizeChanged = pix.size() != m_item->pixmap().size();
    m_item->setPixmap(pix);
    m_scene->setSceneRect(m_item->boundingRect());
    // si es del mismo tamano mantenemos el zoom (para la barra de comparar)
    if (sizeChanged || m_fitMode)
        fit();
    else
        colocarEtiquetas();
}

void ImageView::clear()
{
    m_item->setPixmap(QPixmap());
    m_scene->setSceneRect(QRectF());
    setBandLabels({});
}

void ImageView::setBandLabels(const std::vector<BandLabel>& labels)
{
    m_labels = labels;
    colocarEtiquetas();
}

void ImageView::colocarEtiquetas()
{
    for (QGraphicsItem* it : m_labelItems) {
        m_scene->removeItem(it);
        delete it;
    }
    m_labelItems.clear();
    if (!hasImage())
        return;

    // lo que mide un pixel de pantalla en la imagen, para que no cambien con el zoom
    const double scale = m_view->transform().m11();
    const double px = scale > 0.0 ? 1.0 / scale : 1.0;
    const QFontMetrics fm(m_view->font());
    for (const BandLabel& l : m_labels) {
        auto* bar = new QGraphicsRectItem(l.x0, 0.0, l.x1 - l.x0, 6.0 * px);
        bar->setBrush(l.color);
        bar->setPen(Qt::NoPen);
        bar->setZValue(1);
        m_scene->addItem(bar);
        m_labelItems.push_back(bar);

        // texto largo si cabe en la franja, si no el corto
        const double anchoPantalla = (l.x1 - l.x0) * scale;
        const QString txt = fm.horizontalAdvance(l.text) + 24 < anchoPantalla ? l.text : l.shortText;
        if (txt.isEmpty() || fm.horizontalAdvance(txt) + 12 > anchoPantalla)
            continue;
        auto* fondo = new QGraphicsRectItem(0.0, 0.0, fm.horizontalAdvance(txt) + 12, fm.height() + 6);
        fondo->setBrush(QColor(0, 0, 0, 170));
        fondo->setPen(QPen(l.color, 2));
        fondo->setFlag(QGraphicsItem::ItemIgnoresTransformations);
        fondo->setPos(l.x0 + 6.0 * px, 10.0 * px);
        fondo->setZValue(2);
        auto* texto = new QGraphicsSimpleTextItem(txt, fondo);
        texto->setBrush(Qt::white);
        texto->setFont(m_view->font());
        texto->setPos(6, 3);
        m_scene->addItem(fondo);
        m_labelItems.push_back(fondo);
    }
}

bool ImageView::hasImage() const
{
    return !m_item->pixmap().isNull();
}

void ImageView::zoomIn()
{
    zoom(1.25);
}

void ImageView::zoomOut()
{
    zoom(1.0 / 1.25);
}

void ImageView::fit()
{
    m_fitMode = true;
    if (hasImage())
        m_view->fitInView(m_item, Qt::KeepAspectRatio);
    actualizarSuavizado();
    colocarEtiquetas();
}

void ImageView::zoom(double factor)
{
    if (!hasImage())
        return;
    m_fitMode = false;
    m_view->scale(factor, factor);
    actualizarSuavizado();
    colocarEtiquetas();
}

void ImageView::actualizarSuavizado()
{
    // al reducir suavizamos, al ampliar pixeles nitidos (si no las teselas se ven borrosas)
    const bool reduciendo = m_view->transform().m11() < 1.0;
    m_item->setTransformationMode(reduciendo ? Qt::SmoothTransformation : Qt::FastTransformation);
}

bool ImageView::eventFilter(QObject* obj, QEvent* event)
{
    if (obj == m_view->viewport()) {
        if (event->type() == QEvent::Wheel) {
            const auto* wheel = static_cast<QWheelEvent*>(event);
            zoom(wheel->angleDelta().y() > 0 ? 1.15 : 1.0 / 1.15);
            return true;
        }
        if (event->type() == QEvent::Resize && m_fitMode)
            fit();
    }
    return QObject::eventFilter(obj, event);
}
