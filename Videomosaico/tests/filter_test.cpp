#include "core/Filters.h"
#include <opencv2/imgproc.hpp>
#include <cmath>
#include <iostream>
#include <numeric>
#include <limits>

namespace {
int checks=0, failures=0;
void check(bool ok,const char *message) {
    ++checks;
    if (!ok) { ++failures; std::cerr<<"FALLO: "<<message<<'\n'; }
}
bool same(const cv::Mat &a,const cv::Mat &b) { return cv::norm(a,b,cv::NORM_INF)==0; }
bool rejected(FilterStep s) {
    try { validateFilterStep(s); return false; } catch (const std::exception &) { return true; }
}
cv::Mat run(const cv::Mat &a,Filter f,std::vector<double> values={}) {
    auto s=defaultFilterStep(f);
    if (!values.empty()) s.values=values;
    return applyFilter(a,s);
}
}

int main()
{
    cv::Mat ramp(1,256,CV_8UC3);
    for (int x=0;x<256;++x) ramp.at<cv::Vec3b>(0,x)=cv::Vec3b(x,x,x);
    cv::Mat texture(25,31,CV_8UC3); cv::RNG(21).fill(texture,cv::RNG::UNIFORM,0,256);
    for (int f=0;f<int(Filter::Count);++f) {
        auto s=defaultFilterStep(Filter(f)); s.image=texture;
        for (const cv::Mat &img:{ramp,texture,cv::Mat(1,1,CV_8UC3,cv::Scalar(120,90,250))}) {
            const cv::Mat saved=img.clone(), result=applyFilter(img,s);
            check(result.type()==CV_8UC3 && result.size()==img.size(),"contrato de formato y tamano");
            check(same(saved,img),"el filtro no cambia la entrada");
        }
    }
    check(same(run(run(ramp,Filter::Invert),Filter::Invert),ramp),"doble inversion");
    check(run(ramp,Filter::Add,{30}).at<cv::Vec3b>(0,240)[0]==255,"suma satura sin overflow");
    check(run(ramp,Filter::Subtract,{30}).at<cv::Vec3b>(0,10)[0]==0,"resta no desborda ni toma absoluto");
    check(run(ramp,Filter::Multiply,{2}).at<cv::Vec3b>(0,200)[0]==255,"producto saturado");
    check(run(ramp,Filter::Divide,{2}).at<cv::Vec3b>(0,100)[0]==50,"division");
    check(run(ramp,Filter::Linear,{-1,255}).at<cv::Vec3b>(0,10)[0]==245,"lineal admite pendiente negativa");
    check(same(run(ramp,Filter::Gamma,{1}),ramp),"gamma identidad");
    check(run(ramp,Filter::Gamma,{2}).at<cv::Vec3b>(0,64)[0]==128,"gamma usa exponente inverso");
    check(run(ramp,Filter::Parabola).at<cv::Vec3b>(0,128)[0]==64,"parabola normalizada");
    check(run(ramp,Filter::Root).at<cv::Vec3b>(0,64)[0]==128,"raiz normalizada");
    auto binary=run(ramp,Filter::Threshold,{128});
    check(binary.at<cv::Vec3b>(0,127)[0]==0 && binary.at<cv::Vec3b>(0,128)[0]==255,"umbral incluye igualdad");
    cv::Mat low(1,3,CV_8UC3);
    low.at<cv::Vec3b>(0,0)=cv::Vec3b::all(50); low.at<cv::Vec3b>(0,1)=cv::Vec3b::all(100); low.at<cv::Vec3b>(0,2)=cv::Vec3b::all(150);
    auto stretched=run(low,Filter::Stretch);
    check(stretched.at<cv::Vec3b>(0,0)[0]==0 && stretched.at<cv::Vec3b>(0,1)[0]==128 && stretched.at<cv::Vec3b>(0,2)[0]==255,"estiramiento extremos y medio");
    check(same(run(low,Filter::PercentileStretch,{0,100}),stretched),"percentiles 0-100 son extremos");
    cv::Mat flat(7,9,CV_8UC3,cv::Scalar::all(80));
    check(same(run(flat,Filter::Stretch),flat),"estiramiento constante sin division por cero");
    check(cv::countNonZero(run(flat,Filter::LocalStretch).reshape(1))==0,"estiramiento local constante a cero");
    auto eq=run(low,Filter::Equalize);
    check(eq.at<cv::Vec3b>(0,0)[0]==0 && eq.at<cv::Vec3b>(0,1)[0]==85 && eq.at<cv::Vec3b>(0,2)[0]==170,"ecualizacion acumulada exclusiva de la diapositiva 36");
    check(run(ramp,Filter::Equalize).at<cv::Vec3b>(0,255)[0]==255,"ecualizacion conserva f255=255");
    for (Filter f:{Filter::Sobel,Filter::Scharr,Filter::Canny,Filter::MorphGradient,Filter::TopHat,Filter::BlackHat})
        check(cv::countNonZero(run(flat,f).reshape(1))==0,"imagen constante sin bordes falsos");
    check(same(run(flat,Filter::Laplacian),flat),"perfilado conserva zonas constantes");
    cv::Mat impulse(5,5,CV_8UC3,cv::Scalar::all(100)); impulse.at<cv::Vec3b>(2,2)=cv::Vec3b::all(140);
    auto sharp=run(impulse,Filter::Laplacian);
    check(sharp.at<cv::Vec3b>(2,2)[0]==220 && sharp.at<cv::Vec3b>(1,2)[0]==80,"perfilado conserva el signo de la laplaciana");
    auto sobel=run(ramp,Filter::Sobel);
    check(sobel.at<cv::Vec3b>(0,100)[0]==2,"Sobel usa escala 0.3 fija");
    check(run(flat,Filter::Diagonal).at<cv::Vec3b>(3,3)[0]==128,"derivada diagonal delta128");
    check(same(run(texture,Filter::Custom),texture),"kernel identidad");
    auto min=run(low,Filter::Minimum),max=run(low,Filter::Maximum);
    check(min.at<cv::Vec3b>(0,0)[0]==50 && min.at<cv::Vec3b>(0,2)[0]==100,"minimo borde replicado");
    check(max.at<cv::Vec3b>(0,0)[0]==100 && max.at<cv::Vec3b>(0,2)[0]==150,"maximo borde replicado");
    cv::Mat opened;
    cv::erode(texture,opened,cv::Mat()); cv::dilate(opened,opened,cv::Mat());
    check(same(run(texture,Filter::Open),opened),"apertura equivale a erosion y dilatacion");
    for (Filter f:{Filter::AddImages,Filter::AverageImages,Filter::Difference,Filter::Alpha}) {
        auto s=defaultFilterStep(f); s.image=cv::Mat(2,2,CV_8UC3,cv::Scalar::all(200));
        const auto out=applyFilter(flat,s);
        const int expected=f==Filter::AddImages ? 255 : f==Filter::Difference ? 120 : 140;
        check(out.at<cv::Vec3b>(3,3)[0]==expected,"combinacion sin overflow y ajuste de tamano");
    }
    auto alpha=defaultFilterStep(Filter::Alpha); alpha.image=cv::Mat(7,9,CV_8UC3,cv::Scalar::all(200));
    alpha.mask=cv::Mat(1,1,CV_8U,cv::Scalar(0));
    check(same(applyFilter(flat,alpha),flat),"mascara negra da A");
    alpha.mask.setTo(255); check(same(applyFilter(flat,alpha),alpha.image),"mascara blanca da B");
    alpha.mask.setTo(128); check(applyFilter(flat,alpha).at<cv::Vec3b>(0,0)[0]==140,"mascara gris mezcla");
    auto transition=defaultFilterStep(Filter::Transition); transition.image=texture;
    transition.values={0}; check(same(applyFilter(flat,transition),flat),"transicion empieza en A");
    transition.values={100}; check(same(applyFilter(texture,transition),texture),"transicion termina en B");
    const auto h=imageHistograms(ramp);
    bool uniform=true;
    for (const auto &channel:h) for (double value:channel) uniform &= value==1;
    check(uniform,"histograma completo de 256 bins, incluido 255");
    cv::Mat rgb(1,1,CV_8UC3,cv::Scalar(10,20,30)); const auto ch=imageHistograms(rgb);
    check(ch[1][30]==1 && ch[2][20]==1 && ch[3][10]==1,"canales RGB no intercambiados");
    const auto chained=std::vector<FilterStep>{defaultFilterStep(Filter::Add),defaultFilterStep(Filter::Multiply)};
    check(same(applyFilters(low,chained),filterStages(low,chained).back()),"etapas y resultado usan los mismos parametros");
    auto bad=defaultFilterStep(Filter::Divide); bad.values={0}; check(rejected(bad),"rechaza divisor cero");
    bad=defaultFilterStep(Filter::Gamma); bad.values={std::numeric_limits<double>::quiet_NaN()}; check(rejected(bad),"rechaza NaN");
    bad=defaultFilterStep(Filter::Gaussian); bad.values[0]=4; check(rejected(bad),"rechaza kernel par");
    bad=defaultFilterStep(Filter::Canny); bad.values={100,60}; check(rejected(bad),"rechaza umbrales invertidos");
    bad=defaultFilterStep(Filter::PercentileStretch); bad.values={95,5}; check(rejected(bad),"rechaza percentiles invertidos");
    bad=defaultFilterStep(Filter::Alpha); check(rejected(bad),"exige segunda imagen");
    bad=defaultFilterStep(Filter::Custom); bad.kernel=cv::Mat::ones(2,2,CV_32F); check(rejected(bad),"rechaza matriz par");
    cv::Mat parent(419,387,CV_8UC3);
    cv::RNG(71).fill(parent,cv::RNG::UNIFORM,0,256);
    for (const cv::Mat &a:{parent,parent(cv::Rect(4,5,311,271))}) {
        for (Filter f:{Filter::Sobel,Filter::Scharr,Filter::Laplacian}) {
            cv::Mat dx,dy,reference;
            if (f==Filter::Laplacian) {
                cv::Laplacian(a,dx,CV_16S); dx.convertTo(dx,CV_32F); a.convertTo(dy,CV_32F);
                cv::Mat value=dy-.5*dx; value.convertTo(reference,CV_8U);
            } else {
                const int k=f==Filter::Sobel?3:-1;
                cv::Sobel(a,dx,CV_32F,1,0,k);cv::Sobel(a,dy,CV_32F,0,1,k);
                cv::Mat value;cv::magnitude(dx,dy,value);value.convertTo(reference,CV_8U,.3);
            }
            check(same(run(a,f),reference),"bloques identicos, incluidas uniones y ROI con vecinos");
        }
        auto alphaStep=defaultFilterStep(Filter::Alpha);alphaStep.image=parent.clone();
        alphaStep.mask=cv::Mat(parent.size(),CV_8U);cv::RNG(12).fill(alphaStep.mask,cv::RNG::UNIFORM,0,256);
        cv::Mat b,n,a32,b32,n32,reference;
        cv::resize(alphaStep.image,b,a.size());cv::resize(alphaStep.mask,n,a.size());
        cv::cvtColor(n,n,cv::COLOR_GRAY2BGR);
        a.convertTo(a32,CV_32F);b.convertTo(b32,CV_32F);n.convertTo(n32,CV_32F,1.0/255);
        cv::Mat value=a32.mul(cv::Scalar::all(1)-n32)+b32.mul(n32);value.convertTo(reference,CV_8U);
        check(same(applyFilter(a,alphaStep),reference),"alfa por bloques conserva los pixeles");
        cv::Mat gray;cv::cvtColor(a,gray,cv::COLOR_BGR2GRAY);
        const auto histogram=imageHistograms(a);
        std::array<double,256> expected{};
        for (int y=0;y<gray.rows;++y)for(int x=0;x<gray.cols;++x)++expected[gray.at<uchar>(y,x)];
        check(histogram[0]==expected,"histograma por bloques exacto");
    }
    const std::vector<FilterStep> chain{defaultFilterStep(Filter::Gamma),defaultFilterStep(Filter::Gaussian),defaultFilterStep(Filter::Sobel)};
    const auto stages=filterStages(parent,chain);
    for (bool bands:{false,true}) for (bool cached:{false,true}) {
        const auto comparison=compareFilters(parent,chain,bands,120,cached?stages.back():cv::Mat());
        check(same(comparison.fullResult,stages.back()),"comparacion conserva el resultado completo");
        check(comparison.pixels==parent.total() && comparison.afterHistogram==imageHistograms(stages.back()),"histograma de imagen completa con previa pequena");
        check(std::max(comparison.before.cols,comparison.before.rows)==120,"previa acotada");
        if (bands) {
            std::vector<cv::Mat> small;
            for (const auto &stage:stages) {cv::Mat p;cv::resize(stage,p,comparison.before.size(),0,0,cv::INTER_AREA);small.push_back(p);}
            check(same(comparison.bands,splitBands(small)),"franjas iguales sin guardar todas las etapas");
        }
    }
    check(same(compareFilters(parent,{},true,100).fullResult,parent),"comparacion sin filtros");
    std::cout<<checks-failures<<'/'<<checks<<" comprobaciones correctas\n";
    return failures ? 1 : 0;
}
