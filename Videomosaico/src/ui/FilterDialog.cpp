#include "ui/FilterDialog.h"
#include "core/ImageIO.h"
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <opencv2/imgproc.hpp>
#include <stdexcept>

FilterDialog::FilterDialog(const FilterStep &step, QWidget *parent) : QDialog(parent), m_step(step)
{
    setObjectName("dialogParametrosFiltro");
    const auto &d=filterDefinition(step.filter);
    setWindowTitle(QString::fromUtf8(d.name));
    setMinimumWidth(490);
    auto *layout=new QVBoxLayout(this);
    auto *formula=new QLabel(QString::fromUtf8(d.description),this);
    formula->setWordWrap(true);
    formula->setMinimumHeight(formula->heightForWidth(460));
    layout->addWidget(formula);
    auto *source=new QLabel(QString::fromUtf8(d.source),this);
    layout->addWidget(source);
    auto *form=new QFormLayout;
    layout->addLayout(form);
    std::vector<QDoubleSpinBox*> spins;
    for (size_t i=0;i<d.parameters.size();++i) {
        const auto &p=d.parameters[i];
        auto *spin=new QDoubleSpinBox(this);
        spin->setObjectName(QString("parametro%1").arg(i));
        spin->setDecimals(p.decimals);
        spin->setRange(p.minimum,p.maximum);
        spin->setSingleStep(p.step);
        spin->setValue(step.values[i]);
        spin->setKeyboardTracking(false);
        form->addRow(QString::fromUtf8(p.name),spin);
        spins.push_back(spin);
    }
    if (d.secondImage) {
        auto *load=new QPushButton(step.image.empty() ? tr("Cargar segunda imagen…") : tr("Cambiar segunda imagen…"),this);
        load->setObjectName("btnSegundaImagen");
        layout->addWidget(load);
        auto *info=new QLabel(step.image.empty() ? tr("Falta la segunda imagen.") : tr("Segunda imagen cargada."),this);
        info->setWordWrap(true);
        layout->addWidget(info);
        connect(load,&QPushButton::clicked,this,[this,info] {
            const QString path=QFileDialog::getOpenFileName(this,tr("Segunda imagen"),{},tr("Imágenes (*.png *.jpg *.jpeg *.bmp *.webp *.tif *.tiff)"));
            if (path.isEmpty()) return;
            try {
                cv::Mat image=readImage(std::filesystem::path(path.toStdWString()));
                if (image.empty()) throw std::runtime_error("No se pudo leer la imagen");
                m_step.image=image;
                info->setText(QFileInfo(path).fileName()+tr(" · %1 × %2 px; se adaptará a la entrada.").arg(image.cols).arg(image.rows));
            } catch (const std::exception &e) { QMessageBox::warning(this,tr("Imagen"),QString::fromUtf8(e.what())); }
        });
    }
    if (step.filter==Filter::Alpha) {
        auto *load=new QPushButton(tr("Cargar máscara N…"),this);
        load->setObjectName("btnMascaraAlfa");
        auto *clear=new QPushButton(tr("Usar alfa constante"),this);
        auto *info=new QLabel(step.mask.empty() ? tr("Se usa alfa constante.") : tr("Máscara N cargada."),this);
        info->setWordWrap(true);
        layout->addWidget(load); layout->addWidget(clear); layout->addWidget(info);
        connect(load,&QPushButton::clicked,this,[this,info] {
            const QString path=QFileDialog::getOpenFileName(this,tr("Máscara N"),{},tr("Imágenes (*.png *.jpg *.bmp *.webp *.tif)"));
            if (path.isEmpty()) return;
            try {
                const cv::Mat image=readImage(std::filesystem::path(path.toStdWString()));
                if (image.empty()) throw std::runtime_error("No se pudo leer la mascara");
                cv::cvtColor(image,m_step.mask,cv::COLOR_BGR2GRAY);
                info->setText(QFileInfo(path).fileName()+tr(" · negro: A, blanco: B, gris: mezcla."));
            } catch (const std::exception &e) { QMessageBox::warning(this,tr("Máscara"),QString::fromUtf8(e.what())); }
        });
        connect(clear,&QPushButton::clicked,this,[this,info] { m_step.mask.release(); info->setText(tr("Se usa alfa constante.")); });
    }
    QPlainTextEdit *kernel=nullptr;
    if (step.filter==Filter::Custom) {
        kernel=new QPlainTextEdit(this);
        kernel->setObjectName("editKernel");
        QString text;
        for (int y=0;y<step.kernel.rows;++y) {
            for (int x=0;x<step.kernel.cols;++x) text+=QString::number(step.kernel.at<float>(y,x),'g',8)+" ";
            text+='\n';
        }
        kernel->setPlainText(text);
        kernel->setMaximumHeight(160);
        layout->addWidget(new QLabel(tr("Matriz impar de hasta 15 × 15. Usa punto decimal; no se normaliza automáticamente."),this));
        layout->addWidget(kernel);
    }
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Aplicar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancelar"));
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,this,[this,spins,kernel] {
        try {
            FilterStep candidate=m_step;
            candidate.values.clear();
            for (auto *spin:spins) candidate.values.push_back(spin->value());
            if (kernel) {
                const auto lines=kernel->toPlainText().trimmed().split('\n',Qt::SkipEmptyParts);
                std::vector<std::vector<float>> rows;
                for (const QString &line:lines) {
                    const auto words=line.trimmed().split(QRegularExpression("\\s+"),Qt::SkipEmptyParts);
                    std::vector<float> row;
                    for (const QString &word:words) {
                        bool ok=false; const float value=word.toFloat(&ok);
                        if (!ok) throw std::runtime_error("Coeficiente no valido");
                        row.push_back(value);
                    }
                    if (row.empty() || (!rows.empty() && row.size()!=rows.front().size()))
                        throw std::runtime_error("Todas las filas deben tener el mismo ancho");
                    rows.push_back(row);
                }
                if (rows.empty() || rows.size()>15 || rows.front().size()>15) throw std::runtime_error("Mascara vacia o demasiado grande");
                candidate.kernel=cv::Mat(int(rows.size()),int(rows.front().size()),CV_32F);
                for (int y=0;y<candidate.kernel.rows;++y)
                    for (int x=0;x<candidate.kernel.cols;++x) candidate.kernel.at<float>(y,x)=rows[y][x];
            }
            validateFilterStep(candidate);
            m_step=std::move(candidate);
            accept();
        } catch (const std::exception &e) { QMessageBox::warning(this,tr("Revisa los parámetros"),QString::fromUtf8(e.what())); }
    });
}
