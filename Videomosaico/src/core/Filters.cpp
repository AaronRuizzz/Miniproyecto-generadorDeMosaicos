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
}

void validateFilterStep(const FilterStep &s)
{
    const auto &d = filterDefinition(s.filter);
    if (s.values.size() != d.parameters.size()) throw std::invalid_argument("Numero de parametros incorrecto");
    for (size_t i=0; i<s.values.size(); ++i) {
        const auto &p=d.parameters[i];
        const double v=s.values[i];
        if (!std::isfinite(v) || v<p.minimum || v>p.maximum || (p.decimals==0 && v!=std::floor(v)))
            throw std::invalid_argument("Parametro fuera de rango");
    }
    switch (s.filter) {
    case Filter::PercentileStretch:
        if (s.values[0]>=s.values[1]) throw std::invalid_argument("El percentil inferior debe ser menor que el superior");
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

cv::Mat applyFilter(const cv::Mat &bgr, const FilterStep &s)
{
    CV_Assert(!bgr.empty() && bgr.type()==CV_8UC3);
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
    default: throw std::invalid_argument("Filtro desconocido");
    }
    if (s.filter==Filter::Invert || s.filter==Filter::Gray || s.filter==Filter::Equalize)
        cv::addWeighted(bgr,1-v[0]/100,out,v[0]/100,0,out);
    return out;
}

cv::Mat applyFilters(const cv::Mat &bgr, const std::vector<FilterStep> &steps)
{
    cv::Mat out=bgr;
    for (const auto &s:steps) out=applyFilter(out,s);
    return steps.empty() ? bgr.clone() : out;
}

namespace {

void divisionLine(cv::Mat& img, int x)
{
    const int w = std::max(1, img.cols / 400);
    cv::line(img, {x, 0}, {x, img.rows - 1}, cv::Scalar(0, 0, 0), w + 2);
    cv::line(img, {x, 0}, {x, img.rows - 1}, cv::Scalar(255, 255, 255), w);
}

} // namespace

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
