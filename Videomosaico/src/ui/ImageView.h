#pragma once

#include <QObject>
#include <opencv2/core.hpp>

class QGraphicsPixmapItem;
class QGraphicsScene;
class QGraphicsView;

class ImageView : public QObject
{
    Q_OBJECT

public:
    explicit ImageView(QGraphicsView *view);
    void setImage(const cv::Mat &bgr);
    void clear();
    bool hasImage() const;
    void zoomIn();
    void zoomOut();
    void fit();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    void zoom(double factor);
    void actualizarSuavizado();

    QGraphicsView *m_view;
    QGraphicsScene *m_scene;
    QGraphicsPixmapItem *m_item;
    bool m_fitMode = true;
};
