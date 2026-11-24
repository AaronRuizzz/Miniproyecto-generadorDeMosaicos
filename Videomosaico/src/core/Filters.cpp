#include "core/Filters.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
cv::Mat grayOf(const cv::Mat &bgr) {
    cv::Mat out;
    cv::cvtColor(bgr, out, cv::COLOR_BGR2GRAY);
    return out;
}
cv::Mat toBgr(const cv::Mat &gray) {
    cv::Mat out;
    cv::cvtColor(gray, out, cv::COLOR_GRAY2BGR);
    return out;
}
cv::Mat adapted(const cv::Mat &image, cv::Size size) {
    if (image.size() == size) return image;
    cv::Mat out;
    cv::resize(image, out, size, 0, 0, cv::INTER_LINEAR);
    return out;
}
FilterStep resolved(const FilterStep &input) {
    if (!input.values.empty()) return input;
    FilterStep s = defaultFilterStep(input.filter);
    s.image = input.image;
    s.mask = input.mask;
    if (!input.kernel.empty()) s.kernel = input.kernel;
    const double t = std::clamp(input.intensity, 0.0, 1.0);
    switch (s.filter) {
    case Filter::Invert: case Filter::Gray: case Filter::Equalize: s.values[0] = 100*t; break;
    case Filter::Contrast: s.values[0] = .5+1.5*t; break;
    default: break;
    }
    return s;
}
}

int defaultIntensity(Filter) { return 100; }

void validateFilterStep(const FilterStep &input)
{
    const FilterStep s = resolved(input);
    const auto &d = filterDefinition(s.filter);
    if (s.values.size() != d.parameters.size()) throw std::invalid_argument("Numero de parametros incorrecto");
    for (size_t i=0; i<s.values.size(); ++i) {
        const auto &p=d.parameters[i];
        const double v=s.values[i];
        if (!std::isfinite(v) || v<p.minimum || v>p.maximum || (p.decimals==0 && v!=std::floor(v)))
            throw std::invalid_argument("Parametro fuera de rango");
    }
    switch (s.filter) {
    case Filter::Gaussian: case Filter::Blur: case Filter::Minimum: case Filter::Maximum:
    case Filter::Erode: case Filter::Dilate: case Filter::Open: case Filter::Close:
    case Filter::MorphGradient: case Filter::TopHat: case Filter::BlackHat:
        if (int(s.values[0])%2==0 || int(s.values[1])%2==0)
            throw std::invalid_argument("Los tamanos deben ser impares");
        break;
    case Filter::Median:
        if (int(s.values[0])%2==0) throw std::invalid_argument("La mediana necesita tamano impar");
        break;
    case Filter::PercentileStretch:
        if (s.values[0]>=s.values[1]) throw std::invalid_argument("El percentil inferior debe ser menor que el superior");
        break;
    case Filter::Canny:
        if (s.values[0]>s.values[1]) throw std::invalid_argument("El umbral bajo no puede superar al alto");
        break;
    case Filter::Custom:
        if (s.kernel.empty() || s.kernel.type()!=CV_32FC1 || s.kernel.rows>15 || s.kernel.cols>15
            || s.kernel.rows%2==0 || s.kernel.cols%2==0 || !cv::checkRange(s.kernel))
            throw std::invalid_argument("La mascara debe ser float, finita, impar y de hasta 15x15");
        break;
    default: break;
    }
    if (d.secondImage && (s.image.empty() || s.image.type()!=CV_8UC3))
        throw std::invalid_argument("Carga la segunda imagen del filtro");
    if (!s.mask.empty() && s.mask.type()!=CV_8UC1)
        throw std::invalid_argument("La mascara alfa debe ser gris de 8 bits");
}

ImageHistograms imageHistograms(const cv::Mat &bgr)
{
    CV_Assert(!bgr.empty() && bgr.type()==CV_8UC3);
    ImageHistograms h{};
    cv::Mat gray;
    for (int start=0; start<bgr.rows; start+=128) {
      const int end=std::min(start+128,bgr.rows);
      cv::cvtColor(bgr.rowRange(start,end),gray,cv::COLOR_BGR2GRAY);
      for (int y=start; y<end; ++y) {
        const auto *p=bgr.ptr<cv::Vec3b>(y);
        const auto *g=gray.ptr<uchar>(y-start);
        for (int x=0; x<bgr.cols; ++x) {
            ++h[0][g[x]];
            ++h[1][p[x][2]];
            ++h[2][p[x][1]];
            ++h[3][p[x][0]];
        }
    }
    }
    return h;
}

cv::Mat applyFilter(const cv::Mat &bgr, const FilterStep &input)
{
    CV_Assert(!bgr.empty() && bgr.type()==CV_8UC3);
    const FilterStep s=resolved(input);
    validateFilterStep(s);
    const auto &v=s.values;
    cv::Mat out;
    auto linear=[&](double b, double a) { bgr.convertTo(out, CV_8U, b, a); };
    auto lut=[&](auto function) {
        cv::Mat table(1,256,CV_8U);
        for (int i=0; i<256; ++i) table.at<uchar>(i)=cv::saturate_cast<uchar>(function(double(i)));
        cv::LUT(bgr,table,out);
    };
    switch (s.filter) {
    case Filter::Invert: cv::bitwise_not(bgr,out); break;
    case Filter::Gray: out=toBgr(grayOf(bgr)); break;
    case Filter::Contrast: linear(v[0],128*(1-v[0])); break;
    case Filter::Add: linear(1,v[0]); break;
    case Filter::Subtract: linear(1,-v[0]); break;
    case Filter::Multiply: linear(v[0],0); break;
    case Filter::Divide: linear(1/v[0],0); break;
    case Filter::Linear: linear(v[0],v[1]); break;
    case Filter::Gamma: lut([&](double x){return 255*std::pow(x/255,1/v[0]);}); break;
    case Filter::Parabola: lut([&](double x){return v[0]*x*x+v[1]*x+v[2];}); break;
    case Filter::Root: lut([&](double x){return v[0]*std::sqrt(x)+v[1];}); break;
    case Filter::Threshold: {
        cv::Mat bin;
        cv::compare(grayOf(bgr),v[0],bin,cv::CMP_GE);
        out=toBgr(bin);
        break;
    }
    case Filter::Stretch: case Filter::PercentileStretch: {
        const auto h=imageHistograms(bgr)[0];
        const double lo=s.filter==Filter::Stretch ? 0 : v[0]/100;
        const double hi=s.filter==Filter::Stretch ? 1 : v[1]/100;
        auto percentile=[&](double p) {
            const double rank=p*(bgr.total()-1);
            double accum=0;
            for (int i=0; i<256; ++i) { accum+=h[i]; if (accum>rank) return i; }
            return 255;
        };
        const int m=percentile(lo), M=percentile(hi);
        if (M==m) out=bgr.clone();
        else lut([&](double x){return (x-m)*255.0/(M-m);});
        break;
    }
    case Filter::Equalize: {
        const auto h=imageHistograms(bgr)[0];
        cv::Mat table(1,256,CV_8U,cv::Scalar(0));
        double accum=h[0];
        for (int i=1; i<255; ++i) {
            table.at<uchar>(i)=static_cast<uchar>(accum*255.0/bgr.total());
            accum+=h[i];
        }
        table.at<uchar>(255)=255;
        cv::LUT(bgr,table,out);
        break;
    }
    case Filter::AddImages: cv::add(bgr,adapted(s.image,bgr.size()),out); break;
    case Filter::AverageImages: cv::addWeighted(bgr,.5,adapted(s.image,bgr.size()),.5,0,out); break;
    case Filter::Difference: cv::absdiff(bgr,adapted(s.image,bgr.size()),out); break;
    case Filter::Alpha: {
        const cv::Mat b=adapted(s.image,bgr.size());
        if (s.mask.empty()) cv::addWeighted(bgr,1-v[0]/100,b,v[0]/100,0,out);
        else {
            const cv::Mat mask=adapted(s.mask,bgr.size());
            out.create(bgr.size(),CV_8UC3);
            for (int y=0;y<bgr.rows;y+=128) {
                const int end=std::min(y+128,bgr.rows);
                cv::Mat a32,b32,n32;
                bgr.rowRange(y,end).convertTo(a32,CV_32F);
                b.rowRange(y,end).convertTo(b32,CV_32F);
                toBgr(mask.rowRange(y,end)).convertTo(n32,CV_32F,1.0/255);
                cv::Mat result=a32.mul(cv::Scalar::all(1)-n32)+b32.mul(n32);
                result.convertTo(out.rowRange(y,end),CV_8U);
            }
        }
        break;
    }
    case Filter::Gaussian: cv::GaussianBlur(bgr,out,{int(v[0]),int(v[1])},v[2],v[3]); break;
    case Filter::Blur: cv::blur(bgr,out,{int(v[0]),int(v[1])}); break;
    case Filter::Median: cv::medianBlur(bgr,out,int(v[0])); break;
    case Filter::Sobel: case Filter::Scharr: {
        out.create(bgr.size(),CV_8UC3);
        for (int y=0;y<bgr.rows;y+=128) {
            const int end=std::min(y+128,bgr.rows);
            const cv::Mat rows=bgr.rowRange(y,end);
            cv::Mat dx,dy,mag;
            // la ROI conserva los vecinos de la imagen completa
            if (s.filter==Filter::Sobel) {
                cv::Sobel(rows,dx,CV_32F,1,0,3); cv::Sobel(rows,dy,CV_32F,0,1,3);
            } else {
                cv::Scharr(rows,dx,CV_32F,1,0); cv::Scharr(rows,dy,CV_32F,0,1);
            }
            cv::magnitude(dx,dy,mag);
            mag.convertTo(out.rowRange(y,end),CV_8U,v[0]);
        }
        break;
    }
    case Filter::Laplacian: {
        out.create(bgr.size(),CV_8UC3);
        for (int y=0;y<bgr.rows;y+=128) {
            const int end=std::min(y+128,bgr.rows);
            cv::Mat lap,a;
            cv::Laplacian(bgr.rowRange(y,end),lap,CV_16S);
            bgr.rowRange(y,end).convertTo(a,CV_32F); lap.convertTo(lap,CV_32F);
            cv::Mat result=a-v[0]*lap;
            result.convertTo(out.rowRange(y,end),CV_8U);
        }
        break;
    }
    case Filter::Canny: {
        cv::Mat edges; cv::Canny(grayOf(bgr),edges,v[0],v[1]); out=toBgr(edges); break;
    }
    case Filter::Emboss: cv::Sobel(bgr,out,CV_8U,1,0,3,1,128); break;
    case Filter::Sharpen: {
        cv::Mat kernel(3,3,CV_32F);
        const float coefficients[]{-1,-1,-1,-1,9,-1,-1,-1,-1};
        std::copy_n(coefficients,9,kernel.ptr<float>());
        cv::filter2D(bgr,out,CV_8U,kernel); break;
    }
    case Filter::Diagonal: {
        cv::Mat kernel(3,3,CV_32F);
        const float coefficients[]{-2,-1,0,-1,0,1,0,1,2};
        std::copy_n(coefficients,9,kernel.ptr<float>());
        cv::filter2D(bgr,out,CV_8U,kernel,{-1,-1},128); break;
    }
    case Filter::Custom: cv::filter2D(bgr,out,CV_8U,s.kernel,{-1,-1},v[0]); break;
    case Filter::Minimum: case Filter::Maximum: {
        cv::Mat kernel=cv::Mat::ones(int(v[1]),int(v[0]),CV_8U);
        if (s.filter==Filter::Minimum) cv::erode(bgr,out,kernel,{-1,-1},1,cv::BORDER_REPLICATE);
        else cv::dilate(bgr,out,kernel,{-1,-1},1,cv::BORDER_REPLICATE);
        break;
    }
    case Filter::Erode: case Filter::Dilate: case Filter::Open: case Filter::Close:
    case Filter::MorphGradient: case Filter::TopHat: case Filter::BlackHat: {
        cv::Mat kernel;
        if (int(v[3])==3) kernel=cv::Mat::eye(int(v[1]),int(v[0]),CV_8U);
        else kernel=cv::getStructuringElement(int(v[3]),{int(v[0]),int(v[1])});
        const int ops[]={cv::MORPH_ERODE,cv::MORPH_DILATE,cv::MORPH_OPEN,cv::MORPH_CLOSE,
                         cv::MORPH_GRADIENT,cv::MORPH_TOPHAT,cv::MORPH_BLACKHAT};
        cv::morphologyEx(bgr,out,ops[int(s.filter)-int(Filter::Erode)],kernel,{-1,-1},int(v[2]));
        break;
    }
    case Filter::LocalStretch: {
        const int k=2*int(v[0])+1;
        cv::Mat mini,maxi;
        const cv::Mat kernel=cv::Mat::ones(k,k,CV_8U);
        cv::erode(bgr,mini,kernel,{-1,-1},1,cv::BORDER_REPLICATE);
        cv::dilate(bgr,maxi,kernel,{-1,-1},1,cv::BORDER_REPLICATE);
        cv::Mat numer=bgr-mini, denom=maxi-mini;
        cv::divide(numer,denom,out,255); // 0/0 en entero da 0
        break;
    }
    case Filter::Transition: {
        const int i=int(v[0]); const cv::Mat b=adapted(s.image,bgr.size());
        if (i==100) { out=b.clone(); break; }
        cv::Mat a1,b1;
        cv::blur(bgr,a1,{4*i+1,1}); cv::blur(b,b1,{4*(99-i)+1,1});
        cv::addWeighted(a1,1-i/100.0,b1,i/100.0,0,out);
        break;
    }
    default: throw std::invalid_argument("Filtro desconocido");
    }
    if (s.filter==Filter::Invert || s.filter==Filter::Gray || s.filter==Filter::Equalize)
        cv::addWeighted(bgr,1-v[0]/100,out,v[0]/100,0,out);
    return out;
}

cv::Mat applyFilter(const cv::Mat &bgr, Filter filter, double intensity)
{
    return applyFilter(bgr, FilterStep{filter,intensity});
}

cv::Mat applyFilters(const cv::Mat &bgr, const std::vector<FilterStep> &steps)
{
    cv::Mat out=bgr;
    for (const auto &s:steps) out=applyFilter(out,s);
    return steps.empty() ? bgr.clone() : out;
}

std::vector<cv::Mat> filterStages(const cv::Mat &bgr, const std::vector<FilterStep> &steps)
{
    std::vector<cv::Mat> out{bgr};
    for (const auto &s:steps) out.push_back(applyFilter(out.back(),s));
    return out;
}

namespace {

void divisionLine(cv::Mat& img, int x)
{
    const int w = std::max(1, img.cols / 400);
    cv::line(img, {x, 0}, {x, img.rows - 1}, cv::Scalar(0, 0, 0), w + 2);
    cv::line(img, {x, 0}, {x, img.rows - 1}, cv::Scalar(255, 255, 255), w);
}

} // namespace

cv::Mat splitBands(const std::vector<cv::Mat>& stages)
{
    CV_Assert(!stages.empty());
    const cv::Mat& first = stages.front();
    cv::Mat out = first.clone();
    const int n = static_cast<int>(stages.size());
    for (int i = 1; i < n; ++i) {
        CV_Assert(stages[i].size() == first.size() && stages[i].type() == first.type());
        const int x0 = i * out.cols / n, x1 = (i + 1) * out.cols / n;
        if (x1 > x0)
            stages[i](cv::Rect(x0, 0, x1 - x0, out.rows)).copyTo(out(cv::Rect(x0, 0, x1 - x0, out.rows)));
    }
    for (int i = 1; i < n; ++i)
        divisionLine(out, i * out.cols / n);
    return out;
}

cv::Mat splitCompare(const cv::Mat& filtered, const cv::Mat& original, double fraction)
{
    CV_Assert(filtered.size() == original.size() && filtered.type() == original.type());
    const int x = static_cast<int>(std::lround(std::clamp(fraction, 0.0, 1.0) * original.cols));
    cv::Mat out = original.clone();
    if (x > 0)
        filtered(cv::Rect(0, 0, x, original.rows)).copyTo(out(cv::Rect(0, 0, x, original.rows)));
    // linea de division
    if (x > 0 && x < out.cols)
        divisionLine(out, x);
    return out;
}

FilterComparison compareFilters(const cv::Mat &base, const std::vector<FilterStep> &steps,
                                bool bands, int maxSide, const cv::Mat &cachedResult)
{
    CV_Assert(!base.empty() && maxSide>0);
    CV_Assert(cachedResult.empty() || (cachedResult.size()==base.size() && cachedResult.type()==base.type()));
    FilterComparison result;
    result.pixels=base.total();
    result.beforeHistogram=imageHistograms(base);
    const double scale=std::min(1.0,double(maxSide)/std::max(base.cols,base.rows));
    const cv::Size size(std::max(1,int(std::lround(base.cols*scale))),std::max(1,int(std::lround(base.rows*scale))));
    auto preview=[&](const cv::Mat &image) {
        cv::Mat reduced;
        if (size==image.size()) return image;
        cv::resize(image,reduced,size,0,0,cv::INTER_AREA);
        return reduced;
    };
    result.before=preview(base);
    const int count=int(steps.size())+1;
    if (bands) result.bands=result.before.clone();
    cv::Mat current=base;
    if (!bands && !cachedResult.empty()) current=cachedResult;
    else for (size_t i=0;i<steps.size();++i) {
        current=(i+1==steps.size() && !cachedResult.empty()) ? cachedResult : applyFilter(current,steps[i]);
        if (bands) {
            const cv::Mat small=preview(current);
            const int left=int(i+1)*size.width/count, right=int(i+2)*size.width/count;
            if (right>left) {
                const cv::Rect roi(left,0,right-left,size.height);
                small(roi).copyTo(result.bands(roi));
            }
        }
    }
    result.afterHistogram=imageHistograms(current);
    result.after=preview(current);
    result.fullResult=current;
    if (bands) for (int i=1;i<count;++i) divisionLine(result.bands,i*size.width/count);
    return result;
}
