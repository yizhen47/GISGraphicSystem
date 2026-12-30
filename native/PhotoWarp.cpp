#include "RasterIO.h"
#include <opencv2/imgproc.hpp>
#include <filesystem>
#include <windows.h>

namespace {
namespace fs = std::filesystem;
constexpr int tile=512;

cv::Matx33d inverseTransform(const std::string &matrix)
{
    CPLJSONDocument doc;
    if (!doc.LoadMemory(matrix) || doc.GetRoot().ToArray().Size()!=9)
        throw std::runtime_error("Expected nine homography coefficients");
    auto values=doc.GetRoot().ToArray();
    cv::Matx33d h;
    for (int i=0;i<9;++i) {
        using T=CPLJSONObject::Type;
        auto type=values[i].GetType();
        if (type!=T::Double && type!=T::Integer && type!=T::Long) throw std::runtime_error("Non-numeric homography");
        h.val[i]=values[i].ToDouble();
    }
    cv::Matx33d inv;
    if (!cv::checkRange(h) || cv::invert(h,inv,cv::DECOMP_SVD)<3*DBL_EPSILON)
        throw std::runtime_error("Invalid or singular homography");
    return inv;
}

void writeBand(GDALRasterBand *band, cv::Rect box, cv::Mat data, GDALDataType type)
{
    checkIO(band->RasterIO(GF_Write,box.x,box.y,box.width,box.height,data.data,box.width,box.height,type,0,0));
}

void warpTile(GDALDataset &src, GDALDataset &dst, const cv::Matx33d &inv, cv::Rect box, bool alpha, int mode)
{
    const auto size=dimensions(src);
    int x0=size.width, y0=size.height, x1=0, y1=0;
    cv::Mat_<cv::Vec2d> coords(box.size(),cv::Vec2d(-2,-2));
    // Map target pixel centres in edge coordinates before subtracting the source window origin.
    for (int y=0;y<box.height;++y) for (int x=0;x<box.width;++x) {
        const auto p=inv*cv::Vec3d(box.x+x+.5,box.y+y+.5,1);
        if (p[2]==0) continue;
        const double u=p[0]/p[2], v=p[1]/p[2];
        if (!(u>=0 && u<size.width && v>=0 && v<size.height)) continue;
        coords(y,x)={u,v};
        x0=std::min(x0,int(u)); y0=std::min(y0,int(v));
        x1=std::max(x1,int(u)); y1=std::max(y1,int(v));
    }
    auto *mask=dst.GetRasterBand(1)->GetMaskBand();
    if (x0==size.width) {
        if (!alpha) writeBand(mask,box,cv::Mat::zeros(box.size(),CV_8U),GDT_Byte);
        return;
    }
    const cv::Rect window(cv::Point(std::max(0,x0-1),std::max(0,y0-1)),
                          cv::Point(std::min(size.width-1,x1+1)+1,std::min(size.height-1,y1+1)+1));
    if (std::max(window.width,window.height)>2048) {
        cv::Rect a=box,b=box;
        if (box.width>=box.height) { a.width/=2; b.width-=a.width; b.x+=a.width; }
        else { a.height/=2; b.height-=a.height; b.y+=a.height; }
        warpTile(src,dst,inv,a,alpha,mode);
        warpTile(src,dst,inv,b,alpha,mode);
        return;
    }
    cv::Mat_<cv::Vec2f> map(box.size());
    for (int y=0;y<box.height;++y) for (int x=0;x<box.width;++x) {
        auto p=coords(y,x);
        map(y,x)=p[0]<0 ? cv::Vec2f(-2,-2) : cv::Vec2f(float(p[0]-window.x-.5),float(p[1]-window.y-.5));
    }
    cv::Mat weights,total,out;
    coverage(src,window,window.size()).convertTo(weights,CV_32F,1./255);
    cv::remap(weights,total,map,cv::noArray(),mode);
    if (!alpha) {
        cv::remap(weights,out,map,cv::noArray(),cv::INTER_NEAREST);
        writeBand(mask,box,out>0,GDT_Byte);
    }
    for (int i=1;i<=src.GetRasterCount();++i) {
        auto *band=src.GetRasterBand(i);
        bool useMask=band->GetColorInterpretation()!=GCI_AlphaBand;
        auto data=readBand(band,window,window.size(),GDT_Float32);
        if (useMask) { data.setTo(0,weights==0); data=data.mul(weights); }
        cv::remap(data,out,map,cv::noArray(),mode);
        if (useMask) { cv::divide(out,total,out); out.setTo(0,total==0); }
        if (GDALDataTypeIsInteger(dst.GetRasterBand(i)->GetRasterDataType()))
            for (auto it=out.begin<float>();it!=out.end<float>();++it) *it=std::nearbyint(*it);
        writeBand(dst.GetRasterBand(i),box,out,GDT_Float32);
    }
}
}

void warpPhoto(const std::string &a,const std::string &b,const std::string &output,const std::string &matrix)
{
    const auto target=fs::absolute(fs::u8path(output));
    if (fs::exists(target) && (fs::equivalent(target,fs::u8path(a)) || fs::equivalent(target,fs::u8path(b))))
        throw std::runtime_error("Output must not overwrite an input");
    const auto inv=inverseTransform(matrix);
    auto src=openRaster(a), ref=openRaster(b);
    const auto size=dimensions(*ref);
    auto type=src->GetRasterBand(1)->GetRasterDataType();
    const int count=src->GetRasterCount();
    const uint64_t bytes=uint64_t(count)*GDALGetDataTypeSizeBytes(type)+1;
    const auto tiles=((uint64_t(size.width)+511)/512)*((uint64_t(size.height)+511)/512);
    if (tiles>(8ull<<30)/bytes/tile/tile) throw std::runtime_error("Estimated output exceeds 8 GiB");
    if (fs::space(target.parent_path()).available < tiles*tile*tile*bytes+(256ull<<20))
        throw std::runtime_error("Insufficient disk space for output and reserve");
    auto *driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    if (!driver) throw std::runtime_error("Missing GTiff driver");
    const auto temp=target.parent_path()/(L".gis-warp-"+std::to_wstring(GetCurrentProcessId()));
    if (!fs::create_directory(temp)) throw std::runtime_error("Cannot create temporary output directory");
    struct Cleanup { fs::path path; ~Cleanup(){ std::error_code e; fs::remove_all(path,e); } } cleanup{temp};
    const auto path=temp/L"warp.tif";
    const char *options[]={"TILED=YES","BLOCKXSIZE=512","BLOCKYSIZE=512","BIGTIFF=IF_SAFER","SPARSE_OK=YES",nullptr};
    Dataset dst(driver->Create(path.u8string().c_str(),size.width,size.height,count,type,options),GDALClose);
    if (!dst) throw std::runtime_error("Cannot create output raster");
    double gt[6];
    if (ref->GetGeoTransform(gt)==CE_None) checkIO(dst->SetGeoTransform(gt));
    if (auto *srs=ref->GetSpatialRef()) checkIO(dst->SetSpatialRef(srs));
    bool alpha=false, palette=false;
    for (int i=1;i<=count;++i) {
        auto *band=src->GetRasterBand(i);
        const auto color=band->GetColorInterpretation();
        auto *dest=dst->GetRasterBand(i);
        checkIO(dest->SetColorInterpretation(color));
        if (color==GCI_AlphaBand) alpha=true;
        if (color==GCI_PaletteIndex) { palette=true; checkIO(dest->SetColorTable(band->GetColorTable())); }
    }
    if (!alpha) checkIO(dst->CreateMaskBand(GMF_PER_DATASET));
    for (int y=0;y<size.height;y+=tile) for (int x=0;x<size.width;x+=tile)
        warpTile(*src,*dst,inv,{x,y,std::min(tile,size.width-x),std::min(tile,size.height-y)},alpha,
                 palette ? cv::INTER_NEAREST : cv::INTER_LINEAR);
    checkIO(dst->Close());
    if (!MoveFileExW(path.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot replace output GeoTIFF");
}
