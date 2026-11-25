#pragma once
#include "core/Filters.h"
#include <QGroupBox>
class QComboBox;
class HistogramPlot;

class HistogramPanel : public QGroupBox {
public:
    explicit HistogramPanel(QWidget *parent=nullptr);
    void setHistograms(const ImageHistograms &before, const ImageHistograms &after, size_t pixels);
    void setImages(const cv::Mat &before, const cv::Mat &after);
private:
    QComboBox *m_channel;
    HistogramPlot *m_plot;
};
