#include "RasterIO.h"
#include <ogr_spatialref.h>

static std::string metadata(GDALDataset &src)
{
    CPLJSONObject info;
    info.Add("width", src.GetRasterXSize());
    info.Add("height", src.GetRasterYSize());
    auto *srs = src.GetSpatialRef();
    std::string crs;
    if (srs) {
        const char *authority = srs->GetAuthorityName(nullptr), *code = srs->GetAuthorityCode(nullptr);
        if (authority && code) crs = std::string(authority) + ':' + code;
        else if (srs->GetName()) crs = srs->GetName();
    }
    info.Add("crs", crs);
    info.Add("metric", bool(srs && srs->IsProjected() && srs->GetLinearUnits() == 1));
    double gt[6];
    CPLJSONArray transform;
    if (src.GetGeoTransform(gt) == CE_None)
        for (int i : {1,2,0,4,5,3}) transform.Add(gt[i]);
    info.Add("transform", transform);
    return info.Format(CPLJSONObject::PrettyFormat::Plain);
}

std::string previewPhoto(const std::vector<std::string> &args)
{
    auto src = openRaster(args[1]);
    const auto full = dimensions(*src);
    cv::Rect box({0,0}, full);
    auto size = thumbnail(full,3072);
    if (args[0] == "tile") {
        box = {std::stoi(args[3]),std::stoi(args[4]),std::stoi(args[5]),std::stoi(args[6])};
        size = {std::stoi(args[7]), std::stoi(args[8])};
        if (box.empty() || size.empty() || box.x<0 || box.y<0 || box.x>full.width-box.width || box.y>full.height-box.height)
            throw std::runtime_error("Invalid raster window");
    }
    std::vector<int> bands(3);
    for (int i=1; i<=src->GetRasterCount(); ++i) {
        auto color = src->GetRasterBand(i)->GetColorInterpretation();
        if (color>=GCI_RedBand && color<=GCI_BlueBand) bands[color-GCI_RedBand] = i;
    }
    if (std::find(bands.begin(),bands.end(),0)!=bands.end())
        bands = src->GetRasterCount()>=3 ? std::vector<int>{1,2,3} : std::vector<int>{1};
    auto *mem = GetGDALDriverManager()->GetDriverByName("MEM");
    auto *png = GetGDALDriverManager()->GetDriverByName("PNG");
    if (!mem || !png) throw std::runtime_error("Missing GDAL MEM/PNG driver");
    Dataset image(mem->Create("",size.width,size.height,int(bands.size()),GDT_Byte,nullptr),GDALClose);
    if (!image) throw std::runtime_error("Cannot allocate preview");
    int index=0;
    for (int id : bands) {
        auto *band = src->GetRasterBand(id);
        const auto type = band->GetRasterDataType();
        if (type!=GDT_Byte && type!=GDT_UInt16 && type!=GDT_Int16) throw std::runtime_error("Unsupported raster type");
        auto data = readBand(band,box,size,type,GRIORA_Bilinear);
        if (type!=GDT_Byte) data.convertTo(data,CV_8U,1./257,type==GDT_Int16 ? 32768./257 : 0);
        checkIO(image->GetRasterBand(++index)->RasterIO(GF_Write,0,0,size.width,size.height,data.data,size.width,size.height,GDT_Byte,0,0));
    }
    Dataset output(png->CreateCopy(args[2].c_str(), image.get(), FALSE, nullptr, nullptr, nullptr),GDALClose);
    if (!output) throw std::runtime_error("PNG encoding failed");
    checkIO(output->Close());
    return args[0]=="info" ? metadata(*src) : "";
}
