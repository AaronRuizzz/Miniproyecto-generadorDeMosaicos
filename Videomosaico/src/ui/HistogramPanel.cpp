#include "ui/HistogramPanel.h"
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <numeric>

class HistogramPlot : public QWidget {
public:
    ImageHistograms before{},after{};
    int channel=0;
    double pixels=0;
    explicit HistogramPlot(QWidget *parent) : QWidget(parent) {
        setMinimumHeight(172);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setMouseTracking(true);
        setAccessibleName(tr("Histogramas de entrada y salida; ejes intensidad 0 a 255 y porcentaje de píxeles"));
    }
    QRectF area(int side) const {
        const double w=width()/2.0;
        return {side*w+44,26,w-58,double(height()-77)};
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor ink=palette().color(QPalette::Text);
        const QColor colors[]={QColor(120,120,120),QColor(226,65,68),QColor(38,159,96),QColor(55,128,230)};
        const int first=channel==4 ? 1 : channel, last=channel==4 ? 3 : channel;
        double peak=1;
        for (int c=first;c<=last;++c)
            for (int i=0;i<256;++i) peak=std::max({peak,before[c][i],after[c][i]});
        for (int side=0;side<2;++side) {
            const QRectF r=area(side);
            if (r.width()<2 || r.height()<2) continue;
            const auto &h=side==0 ? before : after;
            p.setPen(ink);
            p.drawText(QRectF(r.left(),0,r.width(),22),Qt::AlignLeft,side==0 ? tr("Antes · entrada a los filtros") : tr("Después · filtros activos"));
            p.setPen(palette().color(QPalette::Mid));
            p.drawLine(r.bottomLeft(),r.bottomRight()); p.drawLine(r.topLeft(),r.bottomLeft());
            for (int k=0;k<=4;++k) {
                const double y=r.bottom()-r.height()*k/4;
                QColor grid=palette().color(QPalette::Mid); grid.setAlpha(70); p.setPen(grid);
                p.drawLine(QPointF(r.left(),y),QPointF(r.right(),y));
                p.setPen(ink);
                p.drawText(QRectF(r.left()-44,y-8,40,16),Qt::AlignRight|Qt::AlignVCenter,
                           QString::number(pixels ? 100*peak/pixels*k/4 : 0,'f',1)+"%");
            }
            for (int c=first;c<=last;++c) {
                QPainterPath line;
                for (int i=0;i<256;++i) {
                    QPointF pt(r.left()+r.width()*i/255,r.bottom()-r.height()*h[c][i]/peak);
                    if (i==0) line.moveTo(pt); else line.lineTo(pt);
                }
                QPainterPath fill=line;
                fill.lineTo(r.bottomRight()); fill.lineTo(r.bottomLeft()); fill.closeSubpath();
                QColor translucent=colors[c]; translucent.setAlpha(28);
                p.fillPath(fill,translucent); p.setPen(QPen(colors[c],1.4)); p.drawPath(line);
            }
            p.setPen(ink);
            p.drawText(QRectF(r.left(),r.bottom()+3,32,18),Qt::AlignLeft,"0");
            p.drawText(QRectF(r.center().x()-20,r.bottom()+3,40,18),Qt::AlignCenter,"128");
            p.drawText(QRectF(r.right()-32,r.bottom()+3,32,18),Qt::AlignRight,"255");
            const int statsChannel=channel==4 ? 0 : channel;
            double mean=0,variance=0;
            for (int i=0;i<256;++i) mean+=i*h[statsChannel][i];
            if (pixels) mean/=pixels;
            for (int i=0;i<256;++i) variance+=(i-mean)*(i-mean)*h[statsChannel][i];
            if (pixels) variance/=pixels;
            const QString stats=tr("%1Media %2 · Desv. %3").arg(channel==4 ? tr("Gris: ") : QString()).arg(mean,0,'f',1).arg(std::sqrt(variance),0,'f',1);
            p.drawText(QRectF(r.left(),r.bottom()+24,r.width(),20),Qt::AlignLeft,stats);
        }
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        for (int side=0;side<2;++side) {
            const QRectF r=area(side);
            if (!r.contains(event->position())) continue;
            const int bin=std::clamp(int(std::lround((event->position().x()-r.left())/r.width()*255)),0,255);
            const auto &h=side==0 ? before : after;
            QString text=tr("Nivel %1").arg(bin);
            const char *names[]={"Gris","Rojo","Verde","Azul"};
            for (int c=channel==4?1:channel;c<=(channel==4?3:channel);++c)
                text+=tr("\n%1: %2 píxeles (%3 %)").arg(QString::fromUtf8(names[c])).arg(h[c][bin],0,'f',0).arg(pixels?100*h[c][bin]/pixels:0,0,'f',2);
            QToolTip::showText(event->globalPosition().toPoint(),text,this);
            return;
        }
        QToolTip::hideText();
    }
};

HistogramPanel::HistogramPanel(QWidget *parent) : QGroupBox(tr("Histograma antes y después"),parent)
{
    setObjectName("groupHistogramas");
    auto *layout=new QVBoxLayout(this);
    auto *bar=new QHBoxLayout;
    bar->addWidget(new QLabel(tr("Canal:"),this));
    m_channel=new QComboBox(this);
    m_channel->setObjectName("comboCanalHistograma");
    m_channel->addItems({tr("Gris"),tr("Rojo"),tr("Verde"),tr("Azul"),tr("RGB")});
    bar->addWidget(m_channel);
    auto *note=new QLabel(tr("256 niveles · misma escala · imagen completa"),this);
    note->setWordWrap(true);
    bar->addWidget(note,1);
    layout->addLayout(bar);
    m_plot=new HistogramPlot(this);
    layout->addWidget(m_plot);
    connect(m_channel,&QComboBox::currentIndexChanged,this,[this](int c){m_plot->channel=c;m_plot->update();});
}

void HistogramPanel::setImages(const cv::Mat &before,const cv::Mat &after)
{
    setHistograms(imageHistograms(before),imageHistograms(after),before.total());
}

void HistogramPanel::setHistograms(const ImageHistograms &before,const ImageHistograms &after,size_t pixels)
{
    m_plot->before=before;
    m_plot->after=after;
    m_plot->pixels=double(pixels);
    m_plot->update();
}
