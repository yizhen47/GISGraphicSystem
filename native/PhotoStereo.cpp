#include "RasterIO.h"
#include <cpl_minixml.h>
#include <opencv2/calib3d.hpp>
#include <filesystem>
#include <limits>

namespace {
using namespace cv;
using XmlElement = const CPLXMLNode *;
std::vector<XmlElement> children(XmlElement node, const char *tag)
{
    std::vector<XmlElement> result;
    for (XmlElement n=node ? node->psChild : nullptr; n; n=n->psNext)
        if (n->eType==CXT_Element && EQUAL(n->pszValue,tag)) result.push_back(n);
    return result;
}
std::string text(XmlElement node, const char *path) { return CPLGetXMLValue(node,path,""); }
double number(XmlElement n, const char *path, const char *fallback="")
{
    const auto *str=CPLGetXMLValue(n,path,fallback);
    char *end=nullptr;
    const double value=CPLStrtod(str,&end);
    if (end==str || *end || !std::isfinite(value)) throw std::runtime_error(std::string("Invalid camera parameter: ")+path);
    return value;
}
struct Camera {
    Vec3d center;
    Matx33d rotation, K;
    Vec<double,5> dist;
    Size size;

    Vec3d ray(Point2d uv) const
    {
        if (!(uv.x>=0 && uv.x<size.width && uv.y>=0 && uv.y<size.height)) throw std::runtime_error("Pixel outside original image");
        std::vector<Point2d> xy;
        undistortPoints(std::vector<Point2d>{uv},xy,K,dist);
        return normalize(rotation.t()*Vec3d(xy[0].x,xy[0].y,1));
    }
    Point2d project(Vec3d delta, Mat jac) const
    {
        const Vec3d q=rotation*delta;
        if (q[2]<=0) throw std::runtime_error("Intersection behind camera");
        std::vector<Point2d> pixel;
        Mat deriv;
        projectPoints(std::vector<Point3d>{Point3d(q)},Vec3d::all(0),Vec3d::all(0),K,dist,pixel,deriv);
        // The translation columns differentiate the projection in camera coordinates.
        jac = deriv.colRange(3,6)*Mat(rotation);
        return pixel[0];
    }
};

Camera loadCamera(XmlElement root,const std::string &path)
{
    const auto name=std::filesystem::u8path(path).filename().u8string();
    XmlElement block=nullptr,group=nullptr,photo=nullptr;
    for (auto b:children(root,"Block"))
        for (auto g:children(CPLGetXMLNode(b,"Photogroups"),"Photogroup"))
            for (auto p:children(g,"Photo")) {
                auto file=std::filesystem::u8path(text(p,"ImagePath")).filename().u8string();
                if (!EQUAL(file.c_str(),name.c_str())) continue;
                if (photo) throw std::runtime_error("Duplicate camera name: "+name);
                photo=p; group=g; block=b;
            }
    if (!photo || text(photo,"Component")=="0" || !CPLGetXMLNode(photo,"Pose.Center"))
        throw std::runtime_error("Missing adjusted camera: "+name);
    int matches=0;
    for (auto s:children(CPLGetXMLNode(root,"SpatialReferenceSystems"),"SRS")) {
        if (text(s,"Id")!=text(block,"SRSId")) continue;
        if (!EQUAL(text(s,"Definition").c_str(),"EPSG:4978")) throw std::runtime_error("Expected EPSG:4978");
        ++matches;
    }
    if (matches!=1 || text(block,"SRSId").empty()) throw std::runtime_error("Missing or ambiguous block SRS");
    if (text(group,"CameraModelType")!="Perspective" || text(group,"CameraOrientation")!="XRightYDown"
        || number(group,"AspectRatio","1")!=1 || number(group,"Skew","0")!=0)
        throw std::runtime_error("Unsupported camera model or orientation");
    Camera c;
    c.size=dimensions(*openRaster(path));
    if (number(group,"ImageDimensions.Width")!=c.size.width || number(group,"ImageDimensions.Height")!=c.size.height)
        throw std::runtime_error("Expected original image dimensions: "+name);
    const double f=number(group,"FocalLength")/number(group,"SensorSize")*c.size.width;
    if (!(f>0 && std::isfinite(f))) throw std::runtime_error("Invalid focal length");
    c.K={f,0,number(group,"PrincipalPoint.x")+.5, 0,f,number(group,"PrincipalPoint.y")+.5, 0,0,1};
    // ContextCapture tangential coefficients use the reverse OpenCV order.
    c.dist={number(group,"Distortion.K1","0"),number(group,"Distortion.K2","0"),number(group,"Distortion.P2","0"),
            number(group,"Distortion.P1","0"),number(group,"Distortion.K3","0")};
    c.center={number(photo,"Pose.Center.x"),number(photo,"Pose.Center.y"),number(photo,"Pose.Center.z")};
    for (int i=0;i<3;++i) for (int j=0;j<3;++j)
        c.rotation(i,j)=number(photo,CPLSPrintf("Pose.Rotation.M_%d%d",i,j));
    return c;
}

CPLJSONObject intersect(const Camera &a, const Camera &b, const CPLJSONObject &point)
{
    auto pixel=[&](const char *key){return point.GetDouble(key,std::numeric_limits<double>::quiet_NaN());};
    const Point2d uv(pixel("ax"),pixel("ay")), vw(pixel("bx"),pixel("by"));
    const auto u=a.ray(uv), v=b.ray(vw), baseline=b.center-a.center;
    const double sine=norm(u.cross(v));
    if (!(sine>std::max(1/a.K(0,0),1/b.K(0,0)))) throw std::runtime_error("Degenerate parallax");
    Vec2d depth;
    solve(Matx<double,3,2>(u[0],-v[0],u[1],-v[1],u[2],-v[2]),baseline,depth,DECOMP_SVD);
    if (std::min(depth[0],depth[1])<=0) throw std::runtime_error("No forward intersection");
    // Solve relative to A to avoid cancellation at ECEF scale.
    Vec3d x=(depth[0]*u+baseline+depth[1]*v)*.5;
    Mat jac(4,3,CV_64F);
    auto residual=[&](Vec3d pos){
        const auto p=a.project(pos,jac.rowRange(0,2))-uv, q=b.project(pos-baseline,jac.rowRange(2,4))-vw;
        return Vec4d(p.x,p.y,q.x,q.y);
    };
    auto r=residual(x);
    for (int step=0;step<60;++step) {
        Vec3d dx;
        if (!solve(jac,r,dx,DECOMP_SVD) || !checkRange(dx)) throw std::runtime_error("Invalid reprojection fit");
        if (norm(dx)<1e-10*(1+norm(x))) break;
        double scale=1;
        while (scale>1e-8) {
            const auto candidate=x-scale*dx;
            if ((a.rotation*candidate)[2]>0 && (b.rotation*(candidate-baseline))[2]>0) {
                auto next=residual(candidate);
                if (norm(next)<norm(r)) { x=candidate; r=next; break; }
            }
            scale*=.5;
        }
        if (scale<=1e-8) break;
        if (step==59) throw std::runtime_error("Reprojection fit did not converge");
    }
    x+=a.center;
    CPLJSONObject out;
    out.Add("x",x[0]); out.Add("y",x[1]); out.Add("z",x[2]);
    out.Add("reproj",norm(r)/std::sqrt(2.)); out.Add("angle",std::atan2(sine,u.dot(v))*180/CV_PI);
    return out;
}
}

std::string stereoPhotos(const std::vector<std::string> &args)
{
    CPLXMLTreeCloser xml(CPLParseXMLFile(args[1].c_str()));
    if (!xml) throw std::runtime_error("Invalid BlocksExchange XML");
    XmlElement root=CPLGetXMLNode(xml.get(),"=BlocksExchange");
    if (!root) throw std::runtime_error("Missing BlocksExchange root");
    auto a=loadCamera(root,args[2]), b=loadCamera(root,args[3]);
    if (cv::norm(a.center-b.center)<1e-6) throw std::runtime_error("Coincident camera centers");
    CPLJSONDocument doc;
    if (!doc.Load(args[4]) || doc.GetRoot().GetType()!=CPLJSONObject::Type::Array) throw std::runtime_error("Invalid point pairs");
    const auto pairs=doc.GetRoot().ToArray();
    CPLJSONArray result;
    for (int i=0;i<pairs.Size();++i) {
        try { result.Add(intersect(a,b,pairs[i])); }
        catch (const std::exception &error) { throw std::runtime_error("Point "+std::to_string(i+1)+": "+error.what()); }
    }
    return result.Format(CPLJSONObject::PrettyFormat::Plain);
}
