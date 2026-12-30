#pragma once
#include <gdal_priv.h>
#include <cpl_json.h>
#include <opencv2/core.hpp>
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using Dataset = std::unique_ptr<GDALDataset, decltype(&GDALClose)>;
inline Dataset openRaster(const std::string &path)
{
    Dataset src(static_cast<GDALDataset *>(GDALOpen(path.c_str(), GA_ReadOnly)), GDALClose);
    if (!src || !src->GetRasterCount()) throw std::runtime_error("Cannot read raster: " + path);
    return src;
}
inline void checkIO(CPLErr error)
{
    if (error != CE_None) throw std::runtime_error(CPLGetLastErrorMsg());
}
inline cv::Size dimensions(GDALDataset &src) { return {src.GetRasterXSize(), src.GetRasterYSize()}; }
inline cv::Size thumbnail(cv::Size size, int limit)
{
    const double scale = std::min(1., double(limit)/std::max(size.width,size.height));
    return {std::max(1, cvRound(size.width*scale)), std::max(1, cvRound(size.height*scale))};
}
inline cv::Mat readBand(GDALRasterBand *band, cv::Rect box, cv::Size size,
                        GDALDataType type, GDALRIOResampleAlg method = GRIORA_NearestNeighbour)
{
    GDALRasterIOExtraArg extra;
    INIT_RASTERIO_EXTRA_ARG(extra);
    extra.eResampleAlg = method;
    int depth = type == GDT_Byte ? CV_8U : type == GDT_UInt16 ? CV_16U : type == GDT_Int16 ? CV_16S : CV_32F;
    cv::Mat data(size, depth);
    checkIO(band->RasterIO(GF_Read, box.x, box.y, box.width, box.height, data.data,
                           size.width, size.height, type, 0, 0, &extra));
    return data;
}
// Band masks are combined when NoData is defined per band. Alpha takes precedence.
inline cv::Mat coverage(GDALDataset &src, cv::Rect box, cv::Size size)
{
    auto *first = src.GetRasterBand(1);
    if (first->GetMaskFlags() & GMF_PER_DATASET)
        return readBand(first->GetMaskBand(), box, size, GDT_Byte);
    for (int i=1; i<=src.GetRasterCount(); ++i) {
        auto *band = src.GetRasterBand(i);
        if (band->GetColorInterpretation() == GCI_AlphaBand)
            return readBand(band, box, size, GDT_Byte);
    }
    cv::Mat mask(size,CV_8U,cv::Scalar(0));
    for (int i=1; i<=src.GetRasterCount(); ++i) {
        auto *band = src.GetRasterBand(i);
        if (band->GetMaskFlags() & GMF_ALL_VALID) { mask.setTo(255); break; }
        mask |= readBand(band->GetMaskBand(),box,size,GDT_Byte);
    }
    return mask;
}
