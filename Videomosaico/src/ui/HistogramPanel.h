#pragma once
#include "core/Filters.h"
#include <QGroupBox>
class QComboBox;
class HistogramPlot;

class HistogramPanel : public QGroupBox {
public:
    explicit HistogramPanel(QWidget *parent=nullptr);
    void setHistograms(const ImageHistograms &before, const ImageHistograms &after, size_t pixels);
private:
    QComboBox *m_channel;
    HistogramPlot *m_plot;
};
