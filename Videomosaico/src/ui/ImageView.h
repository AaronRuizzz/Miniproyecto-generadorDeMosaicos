#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <opencv2/core.hpp>

#include <vector>

class QGraphicsItem;
class QGraphicsPixmapItem;
class QGraphicsScene;
class QGraphicsView;

// etiqueta encima de una franja de la imagen (x en pixeles de la imagen)
struct BandLabel {
    double x0 = 0.0;
    double x1 = 0.0;
    QString text;       // se pone si cabe
    QString shortText;  // si no cabe el largo
    QColor color;
};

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

    // barra de color + texto arriba de cada franja (no cambian de tamano con el zoom)
    void setBandLabels(const std::vector<BandLabel> &labels);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    void zoom(double factor);
    void actualizarSuavizado();
    void colocarEtiquetas();

    QGraphicsView *m_view;
    QGraphicsScene *m_scene;
    QGraphicsPixmapItem *m_item;
    std::vector<BandLabel> m_labels;
    std::vector<QGraphicsItem *> m_labelItems;
    bool m_fitMode = true;
};
