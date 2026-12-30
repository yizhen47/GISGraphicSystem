#include "RasterIO.h"
#include <opencv2/features2d.hpp>
#include <opencv2/calib3d.hpp>
#include <limits>

namespace {
struct Features {
    cv::Point2d scale;
    std::vector<cv::KeyPoint> keys;
    cv::Mat descriptors;
};

Features features(const std::string &path)
{
    auto src = openRaster(path);
    const auto full = dimensions(*src), size = thumbnail(full,2048);
    const cv::Rect box(cv::Point(),full);
    cv::Mat gray(size,CV_32F,cv::Scalar(0)), normalized;
    const int count = src->GetRasterCount() >= 3 ? 3 : 1;
    for (int i=1; i<=count; ++i)
        gray += readBand(src->GetRasterBand(i),box,size,GDT_Float32,GRIORA_Bilinear);
    gray /= count;
    const auto mask = coverage(*src,box,size);
    cv::normalize(gray,normalized,0,255,cv::NORM_MINMAX,CV_8U,mask);
    Features f;
    f.scale = {double(full.width)/size.width,double(full.height)/size.height};
    cv::SIFT::create(5000)->detectAndCompute(normalized,mask,f.keys,f.descriptors);
    if (f.keys.size()<4) throw std::runtime_error("Not enough SIFT features: "+path);
    return f;
}

std::vector<int> ratioMatches(const cv::Mat &a, const cv::Mat &b)
{
    std::vector<std::vector<cv::DMatch>> pairs;
    cv::BFMatcher().knnMatch(a,b,pairs,2);
    std::vector<int> best(a.rows,-1);
    for (const auto &m : pairs)
        if (m.size()==2 && m[0].distance < 0.75*m[1].distance) best[m[0].queryIdx]=m[0].trainIdx;
    return best;
}
}

std::string matchPhotos(const std::string &a, const std::string &b)
{
    auto left=features(a), right=features(b);
    auto forward=ratioMatches(left.descriptors,right.descriptors);
    auto reverse=ratioMatches(right.descriptors,left.descriptors);
    std::vector<cv::Point2d> p,q;
    for (int i=0; i<int(forward.size()); ++i) {
        const int j=forward[i];
        if (j>=0 && reverse[j]==i) { p.push_back(left.keys[i].pt); q.push_back(right.keys[j].pt); }
    }
    if (p.size()<4) throw std::runtime_error("Fewer than four mutual SIFT matches");
    std::vector<uchar> mask;
    if (cv::findHomography(p,q,cv::RANSAC,3,mask).empty()) throw std::runtime_error("Cannot fit homography");
    cv::Point2d center;
    int count=0;
    for (size_t i=0; i<p.size(); ++i) if (mask[i]) { center+=p[i]; ++count; }
    if (count<4) throw std::runtime_error("Too few RANSAC inliers");
    center *= 1./count;
    // Begin at the centre, then maximise minimum separation in both images.
    size_t k=0;
    double nearest=std::numeric_limits<double>::infinity();
    std::vector<double> distance(p.size(),nearest);
    for (size_t i=0; i<p.size(); ++i) {
        if (!mask[i]) { distance[i]=0; continue; }
        const double d=cv::norm(p[i]-center);
        if (d<nearest) { nearest=d; k=i; }
    }
    CPLJSONArray result;
    while (result.Size()<24 && distance[k]>=4) {
        CPLJSONObject point;
        point.Add("ax",(p[k].x+.5)*left.scale.x); point.Add("ay",(p[k].y+.5)*left.scale.y);
        point.Add("bx",(q[k].x+.5)*right.scale.x); point.Add("by",(q[k].y+.5)*right.scale.y);
        point.Add("check",false);
        result.Add(point);
        for (size_t i=0; i<p.size(); ++i)
            distance[i]=std::min({distance[i],cv::norm(p[i]-p[k]),cv::norm(q[i]-q[k])});
        k=std::max_element(distance.begin(),distance.end())-distance.begin();
    }
    if (result.Size()<4) throw std::runtime_error("Too few distinct RANSAC inliers");
    return result.Format(CPLJSONObject::PrettyFormat::Plain);
}
