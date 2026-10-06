#include "ui/ImageView.h"

#include <QEvent>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QImage>
#include <QPixmap>
#include <QWheelEvent>

ImageView::ImageView(QGraphicsView *view)
    : QObject(view), m_view(view), m_scene(new QGraphicsScene(this)), m_item(new QGraphicsPixmapItem)
{
    m_scene->addItem(m_item);
    m_view->setScene(m_scene);
    m_view->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    m_view->setDragMode(QGraphicsView::ScrollHandDrag);
    m_view->setBackgroundBrush(QColor(40, 40, 40));
    m_view->viewport()->installEventFilter(this);
}

void ImageView::setImage(const cv::Mat &bgr)
{
    if (bgr.empty()) {
        clear();
        return;
    }
    const QImage imagen(bgr.data, bgr.cols, bgr.rows, static_cast<qsizetype>(bgr.step), QImage::Format_BGR888);
    const QPixmap pix = QPixmap::fromImage(imagen.copy());
    const bool cambiaTamano = pix.size() != m_item->pixmap().size();
    m_item->setPixmap(pix);
    m_scene->setSceneRect(m_item->boundingRect());
    if (cambiaTamano || m_fitMode)
        fit();
}

void ImageView::clear()
{
    m_item->setPixmap(QPixmap());
    m_scene->setSceneRect(QRectF());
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
}

void ImageView::zoom(double factor)
{
    if (!hasImage())
        return;
    m_fitMode = false;
    m_view->scale(factor, factor);
    actualizarSuavizado();
}

void ImageView::actualizarSuavizado()
{
    // al ampliar se ven los pixeles sin emborronarlos
    m_item->setTransformationMode(m_view->transform().m11() < 1.0
        ? Qt::SmoothTransformation : Qt::FastTransformation);
}

bool ImageView::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == m_view->viewport()) {
        if (event->type() == QEvent::Wheel) {
            const auto *rueda = static_cast<QWheelEvent *>(event);
            const int delta = rueda->angleDelta().y() != 0 ? rueda->angleDelta().y() : rueda->pixelDelta().y();
            if (delta != 0)
                zoom(delta > 0 ? 1.15 : 1.0 / 1.15);
            return true;
        }
        if (event->type() == QEvent::Resize && m_fitMode)
            fit();
    }
    return QObject::eventFilter(obj, event);
}
