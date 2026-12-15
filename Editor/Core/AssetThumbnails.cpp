#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "AssetThumbnails.h"
#include "Scripting/ScriptSource.h"
#include "Renderer/MaterialAsset.h"
#include "Animation/FbxImport.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <wincodec.h>
#include <objbase.h>
#include <DDSTextureLoader.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cfloat>
#include <chrono>
#include <initializer_list>
#include <cstdint>
#include <cwctype>
#include <fstream>
#include <future>
#include <limits>
#include <map>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
namespace
{
    std::wstring Lower(std::wstring text)
    {
        for (auto& c : text) c = static_cast<wchar_t>(std::towlower(c));
        return text;
    }
    bool Is(const std::wstring& value, std::initializer_list<const wchar_t*> choices)
    {
        return std::any_of(choices.begin(), choices.end(), [&](auto c) { return value == c; });
    }
    bool InFolder(const fs::path& path, const wchar_t* name)
    {
        for (const auto& part : path.parent_path())
            if (Lower(part.wstring()) == name) return true;
        return false;
    }
    bool HasPreview(AssetVisual v)
    {
        return v == AssetVisual::Texture || v == AssetVisual::Skybox ||
            v == AssetVisual::Material || v == AssetVisual::Model;
    }

    constexpr int Size = 96;
    struct Image
    {
        UINT width = 0, height = 0;
        std::vector<uint32_t> pixels;
        fs::path dependency;
        fs::file_time_type dependencyTime{};
        bool animationOnly = false;
    };
    fs::file_time_type Modified(const fs::path& path)
    {
        std::error_code ec;
        return fs::last_write_time(path, ec);
    }
    uint32_t Pixel(float r, float g, float b, float a = 1.f)
    {
        auto channel = [](float x) { return uint32_t(std::clamp(x, 0.f, 1.f)*255.f + .5f); };
        return channel(r) | (channel(g)<<8) | (channel(b)<<16) | (channel(a)<<24);
    }

    // Decode at thumbnail size, not full asset resolution. WIC handles PNG,
    // JPEG, BMP, GIF, TIFF, etc. A worker owns its own COM apartment.
    Image ReadImage(const fs::path& path)
    {
        Image result;
        ComPtr<IWICImagingFactory> factory;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(factory.GetAddressOf())))) return result;
        ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf()))) return result;
        ComPtr<IWICBitmapFrameDecode> frame;
        UINT w=0,h=0;
        if (FAILED(decoder->GetFrame(0,frame.GetAddressOf())) ||
            FAILED(frame->GetSize(&w,&h)) || !w || !h) return result;
        const double scale = std::min(1.0, double(Size)/std::max(w,h));
        w=std::max(1u,UINT(w*scale+.5)); h=std::max(1u,UINT(h*scale+.5));
        ComPtr<IWICBitmapScaler> scaler;
        ComPtr<IWICFormatConverter> converter;
        if (FAILED(factory->CreateBitmapScaler(scaler.GetAddressOf())) ||
            FAILED(scaler->Initialize(frame.Get(),w,h,WICBitmapInterpolationModeFant)) ||
            FAILED(factory->CreateFormatConverter(converter.GetAddressOf())) ||
            FAILED(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppRGBA,
                WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) return result;
        result.pixels.resize(size_t(w)*h);
        if (FAILED(converter->CopyPixels(nullptr,w*4,UINT(result.pixels.size()*4),
            reinterpret_cast<BYTE*>(result.pixels.data())))) return {};
        result.width=w; result.height=h;
        return result;
    }

    Image MaterialPreview(const fs::path& path,const fs::path& root)
    {
        const auto m=MaterialAsset::Load(path);
        Image image; image.width=image.height=Size; image.pixels.resize(Size*Size);
        Image albedo;
        if (!m.albedo.empty())
        {
            image.dependency=root/fs::u8path(m.albedo);
            image.dependencyTime=Modified(image.dependency);
            albedo=ReadImage(image.dependency);
        }
        constexpr float pi=3.14159265359f;
        for (int y=0;y<Size;++y) for (int x=0;x<Size;++x)
        {
            const float nx=(x+.5f-Size*.5f)/(Size*.46f);
            const float ny=(Size*.5f-y-.5f)/(Size*.46f);
            const float r2=nx*nx+ny*ny;
            if (r2>=1) continue;
            const float nz=std::sqrt(1-r2);
            float r=m.color.x,g=m.color.y,b=m.color.z,a=m.color.w;
            if (!albedo.pixels.empty())
            {
                const float u=.5f+std::atan2(nx,nz)/(2*pi);
                const float v=.5f-std::asin(ny)/pi;
                const auto t=albedo.pixels[std::min(albedo.height-1,UINT(v*albedo.height))*albedo.width+
                    std::min(albedo.width-1,UINT(u*albedo.width))];
                r*=float(t&255)/255; g*=float((t>>8)&255)/255; b*=float((t>>16)&255)/255;
                a*=float((t>>24)&255)/255;
            }
            if(m.alphaCutoff>0.f && a<m.alphaCutoff) continue;
            const float diffuse=.26f+.74f*std::max(0.f,-nx*.38f+ny*.55f+nz*.74f);
            const float spec=std::pow(std::max(0.f,-nx*.20f+ny*.30f+nz*.93f),6+70*(1-m.roughness))*
                (.12f+.45f*m.metallic)*(1-.65f*m.roughness);
            const float light=m.unlit?1.f:diffuse, shine=m.unlit?0.f:spec;
            image.pixels[y*Size+x]=Pixel(r*light+shine+m.emission.x*m.emissionIntensity,
                g*light+shine+m.emission.y*m.emissionIntensity,b*light+shine+m.emission.z*m.emissionIntensity,
                m.transparent && m.alphaCutoff<=0.f?a:1.f);
        }
        return image;
    }

    struct Point { float x,y,z; };
    struct Mesh { std::vector<Point> vertices; std::vector<uint32_t> indices; };
    Mesh ReadObj(const fs::path& path)
    {
        // Only geometry is needed for a neutral, shaded thumbnail.
        Mesh mesh;
        std::ifstream file(path);
        std::string line;
        while (std::getline(file,line))
        {
            std::istringstream input(line);
            std::string type; input>>type;
            if (type=="v")
            {
                Point p{};
                if (input>>p.x>>p.y>>p.z) { p.z=-p.z; mesh.vertices.push_back(p); }
            }
            else if (type=="f")
            {
                std::vector<uint32_t> face;
                std::string token;
                while (input>>token)
                {
                    if (token[0]=='#') break;
                    try
                    {
                        const auto index=std::stoll(token.substr(0,token.find('/')));
                        const auto n=static_cast<int64_t>(mesh.vertices.size());
                        const auto i=index<0?n+index:index-1;
                        if(i<0 || i>=n) { face.clear(); break; }
                        face.push_back(static_cast<uint32_t>(i));
                    }
                    catch (...) { face.clear(); break; }
                }
                for(size_t i=2;i<face.size();++i)
                    mesh.indices.insert(mesh.indices.end(),{face[0],face[i-1],face[i]});
            }
        }
        return mesh;
    }
    Mesh ReadFbx(const fs::path& path)
    {
        using namespace DirectX;
        const auto data=CrashOut::ImportFbxModel(path);
        const auto globals=data.skeleton.GlobalMatrices(data.skeleton.RestPose());
        std::vector<XMFLOAT4X4> palette;
        for(const auto& binding:data.bindings)
        {
            XMFLOAT4X4 m;
            XMStoreFloat4x4(&m,XMLoadFloat4x4(&binding.inverseBind)*XMLoadFloat4x4(&globals[binding.node]));
            palette.push_back(m);
        }
        Mesh mesh;
        mesh.indices=data.indices;
        mesh.vertices.reserve(data.vertices.size());
        for(size_t i=0;i<data.vertices.size();++i)
        {
            const auto& v=data.vertices[i].position;
            const auto p=XMVectorSet(v.x,v.y,v.z,1);
            auto result=XMVectorZero();
            for(const auto& w:data.influences[i])
                result=XMVectorAdd(result,XMVectorScale(XMVector3TransformCoord(p,XMLoadFloat4x4(&palette[w.binding])),w.weight));
            mesh.vertices.push_back({XMVectorGetX(result),XMVectorGetY(result),XMVectorGetZ(result)});
        }
        return mesh;
    }
    float Edge(const Point& a,const Point& b,float x,float y)
    {
        return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);
    }
    Image ModelPreview(const fs::path& path)
    {
        const auto ext=Lower(path.extension().wstring());
        const bool fbx=ext==L".fbx";
        if(!fbx && ext!=L".obj") return {};
        Mesh mesh;
        try { mesh=fbx?ReadFbx(path):ReadObj(path); }
        catch (const std::exception& e)
        {
            Image result;
            // FBX files with no mesh are frequently animation-only clips.
            result.animationOnly=fbx && std::string(e.what()).find("no triangle mesh")!=std::string::npos;
            return result;
        }
        if(mesh.vertices.empty() || mesh.indices.size()<3) return {};
        Point lo{FLT_MAX,FLT_MAX,FLT_MAX},hi{-FLT_MAX,-FLT_MAX,-FLT_MAX};
        for(auto& p:mesh.vertices)
        {
            if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)) return {};
            // Three-quarter orthographic view, looking slightly down.
            const float x=p.x*.82f-p.z*.57f, z=p.x*.57f+p.z*.82f;
            p={x,p.y*.92f-z*.39f,p.y*.39f+z*.92f};
            if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)) return {};
            lo.x=std::min(lo.x,p.x); lo.y=std::min(lo.y,p.y); lo.z=std::min(lo.z,p.z);
            hi.x=std::max(hi.x,p.x); hi.y=std::max(hi.y,p.y); hi.z=std::max(hi.z,p.z);
        }
        const float span=std::max(hi.x-lo.x,hi.y-lo.y);
        if(!std::isfinite(span)||span<=1e-20f || !std::isfinite(hi.z-lo.z) || (hi.z-lo.z)/span>1e10f) return {};
        const float scale=Size*.86f/span;
        for(auto& p:mesh.vertices)
            p={((p.x-lo.x)-(hi.x-lo.x)*.5f)*scale+Size*.5f,
                Size*.5f-((p.y-lo.y)-(hi.y-lo.y)*.5f)*scale,(p.z-lo.z)*scale};
        Image result; result.width=result.height=Size; result.pixels.resize(Size*Size);
        std::vector<float> depth(Size*Size,-FLT_MAX);
        // Full geometry for small files; cap work on very large assets.
        const size_t step=std::max<size_t>(1,(mesh.indices.size()/3+149999)/150000);
        for(size_t i=0;i+2<mesh.indices.size();i+=3*step)
        {
            const auto a=mesh.vertices[mesh.indices[i]], b=mesh.vertices[mesh.indices[i+1]], c=mesh.vertices[mesh.indices[i+2]];
            const float area=Edge(a,b,c.x,c.y);
            if(std::abs(area)<1e-5f) continue;
            const float nx=(b.y-a.y)*(c.z-a.z)-(b.z-a.z)*(c.y-a.y);
            const float ny=(b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z);
            const float len=std::sqrt(nx*nx+ny*ny+area*area);
            if(!std::isfinite(len)||len<=0) continue;
            const float shade=.35f+.65f*std::abs((nx*-.4f+ny*-.6f+area*.69f)/len);
            const auto color=Pixel(.63f*shade,.81f*shade,.91f*shade);
            const int x0=std::clamp(int(std::floor(std::min({a.x,b.x,c.x}))),0,Size-1);
            const int x1=std::clamp(int(std::ceil(std::max({a.x,b.x,c.x}))),0,Size-1);
            const int y0=std::clamp(int(std::floor(std::min({a.y,b.y,c.y}))),0,Size-1);
            const int y1=std::clamp(int(std::ceil(std::max({a.y,b.y,c.y}))),0,Size-1);
            for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x)
            {
                const float u=Edge(b,c,x+.5f,y+.5f)/area;
                const float v=Edge(c,a,x+.5f,y+.5f)/area;
                const float w=1-u-v;
                if(u<0||v<0||w<0) continue;
                const float z=u*a.z+v*b.z+w*c.z;
                const int index=y*Size+x;
                if(z>depth[index]) { depth[index]=z; result.pixels[index]=color; }
            }
        }
        if(std::none_of(result.pixels.begin(),result.pixels.end(),[](auto p){return p!=0;})) return {};
        return result;
    }
    Image Build(const fs::path& path,const fs::path& root,AssetVisual kind)
    {
        const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        struct Apartment { HRESULT hr; ~Apartment(){if(SUCCEEDED(hr)) CoUninitialize();} } apartment{com};
        try
        {
            if(kind==AssetVisual::Model) return ModelPreview(path);
            if(kind==AssetVisual::Material) return Lower(path.extension().wstring())==L".material"?MaterialPreview(path,root):Image{};
            return ReadImage(path);
        }
        catch (...) { return {}; }
    }

    struct Preview
    {
        ComPtr<ID3D11ShaderResourceView> view;
        UINT width=0,height=0;
        fs::file_time_type time{},dependencyTime{};
        fs::path dependency;
        int lastUsed=0;
        bool animationOnly=false;
    };
    void Upload(ID3D11Device* device,const Image& image,Preview& preview)
    {
        if(!image.width||!image.height||image.pixels.empty()) return;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=image.width; desc.Height=image.height;
        desc.MipLevels=desc.ArraySize=1; desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count=1; desc.Usage=D3D11_USAGE_IMMUTABLE; desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{}; data.pSysMem=image.pixels.data(); data.SysMemPitch=image.width*4;
        ComPtr<ID3D11Texture2D> texture;
        if(SUCCEEDED(device->CreateTexture2D(&desc,&data,texture.GetAddressOf())) &&
            SUCCEEDED(device->CreateShaderResourceView(texture.Get(),nullptr,preview.view.GetAddressOf())))
        { preview.width=image.width; preview.height=image.height; }
    }
    void LoadDds(ID3D11Device* device,const fs::path& path,Preview& preview)
    {
        ComPtr<ID3D11Resource> resource;
        ComPtr<ID3D11ShaderResourceView> view;
        if(FAILED(DirectX::CreateDDSTextureFromFile(device,path.c_str(),resource.GetAddressOf(),view.GetAddressOf(),256))) return;
        ComPtr<ID3D11Texture2D> texture;
        if(!resource.Get() || !view.Get() || FAILED(resource.As(&texture))) return;
        D3D11_TEXTURE2D_DESC desc{}; texture->GetDesc(&desc);
        D3D11_SHADER_RESOURCE_VIEW_DESC srv{}; view->GetDesc(&srv);
        if(srv.ViewDimension==D3D11_SRV_DIMENSION_TEXTURE2D)
        {
            preview.view=std::move(view); preview.width=desc.Width; preview.height=desc.Height;
            return;
        }
        // ImGui's shader samples Texture2D, not TextureCube/Texture2DArray.
        // Copy one face (the +Z face for cubemaps) into a regular 2D preview.
        if(desc.ArraySize<2) return;
        const UINT face=(desc.MiscFlags&D3D11_RESOURCE_MISC_TEXTURECUBE) && desc.ArraySize>=6?4:0;
        const UINT originalMips=desc.MipLevels;
        desc.ArraySize=desc.MipLevels=1; desc.MiscFlags=0;
        desc.Usage=D3D11_USAGE_DEFAULT; desc.CPUAccessFlags=0; desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> faceTexture;
        if(FAILED(device->CreateTexture2D(&desc,nullptr,faceTexture.GetAddressOf()))) return;
        ComPtr<ID3D11DeviceContext> context; device->GetImmediateContext(context.GetAddressOf());
        context->CopySubresourceRegion(faceTexture.Get(),0,0,0,0,texture.Get(),
            D3D11CalcSubresource(0,face,originalMips),nullptr);
        D3D11_SHADER_RESOURCE_VIEW_DESC faceSrv{};
        faceSrv.Format=srv.Format; faceSrv.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;
        faceSrv.Texture2D.MipLevels=1;
        if(SUCCEEDED(device->CreateShaderResourceView(faceTexture.Get(),&faceSrv,preview.view.GetAddressOf())))
        { preview.width=desc.Width; preview.height=desc.Height; }
    }
}

AssetVisual GetAssetVisual(const fs::path& path,bool folder)
{
    if(folder) return AssetVisual::Folder;
    const auto ext=Lower(path.extension().wstring());
    if(ScriptSource::IsSourceFile(path) || Is(ext,{L".cs",L".lua",L".py",L".js"})) return AssetVisual::Script;
    if(Is(ext,{L".animgraph",L".anim",L".animation",L".blendspace"}) ||
        (ext==L".fbx" && InFolder(path,L"animations"))) return AssetVisual::Animation;
    if(Is(ext,{L".wav",L".mp3",L".ogg",L".flac",L".aac",L".m4a",L".wma",L".aiff"})) return AssetVisual::Audio;
    if(ext==L".ui") return AssetVisual::UI;
    if(ext==L".ttf"||ext==L".otf")return AssetVisual::Font;
    if(ext==L".material"||ext==L".mtl") return AssetVisual::Material;
    if(Is(ext,{L".obj",L".fbx",L".gltf",L".glb",L".dae",L".blend",L".stl"})) return AssetVisual::Model;
    if(Is(ext,{L".png",L".jpg",L".jpeg",L".bmp",L".dds",L".tif",L".tiff",L".gif",L".tga",L".hdr",L".exr",L".webp",L".ico"}))
        return InFolder(path,L"skyboxes")?AssetVisual::Skybox:AssetVisual::Texture;
    if(Is(ext,{L".hlsl",L".hlsli",L".glsl",L".shader",L".cso"})) return AssetVisual::Shader;
    if(ext==L".prefab") return AssetVisual::Prefab;
    if(ext==L".scene"||(ext==L".json"&&InFolder(path,L"scenes"))) return AssetVisual::Scene;
    if(Is(ext,{L".zip",L".7z",L".rar",L".tar",L".gz"})) return AssetVisual::Archive;
    return AssetVisual::File;
}
const char* AssetVisualName(AssetVisual visual)
{
    switch(visual)
    {
    case AssetVisual::Folder:return "Folder";
    case AssetVisual::Script:return "Script";
    case AssetVisual::Animation:return "Animation";
    case AssetVisual::UI:return "UI Asset";
    case AssetVisual::Font:return "Font";
    case AssetVisual::Audio:return "Audio";
    case AssetVisual::Texture:return "Texture";
    case AssetVisual::Material:return "Material";
    case AssetVisual::Model:return "Model";
    case AssetVisual::Skybox:return "Skybox";
    case AssetVisual::Shader:return "Shader";
    case AssetVisual::Scene:return "Scene";
    case AssetVisual::Prefab:return "Prefab";
    case AssetVisual::Archive:return "Archive";
    default:return "File";
    }
}

void DrawAssetIcon(ImDrawList* d,ImVec2 min,ImVec2 max,AssetVisual kind,ImU32 folderColor)
{
    // Original, resolution-independent artwork in a 64x64 view box.
    const float s=std::min(max.x-min.x,max.y-min.y)/64.f;
    const ImVec2 origin((min.x+max.x-64*s)*.5f,(min.y+max.y-64*s)*.5f);
    auto p=[&](float x,float y){return ImVec2(origin.x+x*s,origin.y+y*s);};
    auto rect=[&](float x,float y,float w,float h,ImU32 c,float r=3.f){d->AddRectFilled(p(x,y),p(x+w,y+h),c,r*s);};
    auto line=[&](float x,float y,float xx,float yy,ImU32 c,float w=3.f){d->AddLine(p(x,y),p(xx,yy),c,w*s);};
    auto circle=[&](float x,float y,float r,ImU32 c){d->AddCircleFilled(p(x,y),r*s,c,32);};
    const ImU32 white=IM_COL32(231,239,247,255), dark=IM_COL32(40,52,66,255);
    const ImU32 blue=IM_COL32(100,179,231,255), green=IM_COL32(111,211,172,255);
    const ImU32 violet=IM_COL32(173,146,238,255), gold=IM_COL32(245,179,90,255);
    if(kind==AssetVisual::Folder)
    {
        const auto shade=[&](float brightness,float whiteMix=0.f) {
            const auto component=[&](int shift) {
                const float c=float((folderColor>>shift)&255)*brightness;
                return int(std::clamp(c+(255.f-c)*whiteMix,0.f,255.f));
            };
            return IM_COL32(component(IM_COL32_R_SHIFT),component(IM_COL32_G_SHIFT),
                component(IM_COL32_B_SHIFT),255);
        };
        rect(5,12,25,15,shade(.78f),4);
        rect(5,19,54,36,shade(.89f),5);
        d->AddQuadFilled(p(8,28),p(60,28),p(55,55),p(5,55),folderColor);
        line(10,28,57,28,shade(1.f,.40f),1.5f);
        return;
    }
    if(kind==AssetVisual::Font)
    {
        rect(5,5,54,54,IM_COL32(65,92,139,255),5);
        line(16,45,29,17,IM_COL32(230,239,250,255),4);
        line(29,17,42,45,IM_COL32(230,239,250,255),4);
        line(22,34,36,34,IM_COL32(230,239,250,255),3);
        return;
    }
    if(kind==AssetVisual::UI)
    {
        rect(4,8,56,48,IM_COL32(46,111,135,255),5);
        rect(9,14,46,7,IM_COL32(172,224,237,255));
        rect(9,26,19,23,IM_COL32(113,181,200,255));
        rect(32,26,23,8,IM_COL32(185,221,232,255));
        rect(32,40,23,9,IM_COL32(185,221,232,255));
        return;
    }
    if(kind==AssetVisual::Model || kind==AssetVisual::Prefab)
    {
        const auto color=kind==AssetVisual::Prefab?violet:blue;
        d->AddQuadFilled(p(32,6),p(57,20),p(32,34),p(7,20),color);
        d->AddQuadFilled(p(7,20),p(32,34),p(32,58),p(7,44),IM_COL32(70,116,161,255));
        d->AddQuadFilled(p(32,34),p(57,20),p(57,44),p(32,58),IM_COL32(105,147,192,255));
        line(32,34,32,58,white,1.3f); line(7,20,32,34,white,1.3f); line(32,34,57,20,white,1.3f);
        return;
    }
    if(kind==AssetVisual::Material)
    {
        circle(32,33,25,IM_COL32(104,124,145,255));
        circle(28,28,20,IM_COL32(147,171,192,255));
        circle(24,22,10,IM_COL32(196,214,228,255));
        circle(21,19,4,white);
        return;
    }
    if(kind==AssetVisual::Texture || kind==AssetVisual::Skybox || kind==AssetVisual::Scene)
    {
        rect(5,9,54,46,kind==AssetVisual::Skybox?IM_COL32(72,116,175,255):IM_COL32(71,108,124,255),5);
        circle(44,21,6,gold);
        d->AddTriangleFilled(p(8,50),p(24,24),p(42,50),green);
        d->AddTriangleFilled(p(28,50),p(44,32),p(57,50),IM_COL32(174,209,196,255));
        if(kind==AssetVisual::Skybox) d->AddCircle(p(32,32),28*s,white,32,1.5f*s);
        return;
    }
    if(kind==AssetVisual::Audio)
    {
        rect(6,6,52,52,IM_COL32(49,87,83,255),10);
        const float h[]={8,16,30,44,26,38,19,8};
        for(int i=0;i<8;++i) rect(11+i*5.5f,32-h[i]*.5f,3.2f,h[i],green,1.6f);
        return;
    }
    if(kind==AssetVisual::Animation)
    {
        rect(6,7,52,50,IM_COL32(82,61,124,255),7);
        line(13,44,27,19,violet);line(27,19,41,38,violet);line(41,38,52,15,violet);
        for(auto q:{p(13,44),p(27,19),p(41,38),p(52,15)}) d->AddCircleFilled(q,4*s,white);
        return;
    }
    // Document-shaped icons use individual, recognizable symbols.
    rect(12,5,40,54,IM_COL32(139,160,181,255),5);
    d->AddTriangleFilled(p(39,5),p(52,18),p(39,18),white);
    rect(15,24,34,29,dark,4);
    if(kind==AssetVisual::Script)
    {
        line(26,31,20,38,green); line(20,38,26,45,green);
        line(38,31,44,38,green); line(44,38,38,45,green);
        line(34,28,30,48,white,2);
    }
    else if(kind==AssetVisual::Shader)
    {
        d->AddQuadFilled(p(35,25),p(20,40),p(30,40),p(29,51),gold);
        d->AddQuadFilled(p(35,25),p(33,35),p(44,35),p(29,51),gold);
    }
    else if(kind==AssetVisual::Archive)
    {
        for(int i=0;i<5;++i) rect(28+(i%2)*4,24+i*4,5,3,gold,0);
        rect(27,45,10,6,gold,1);
    }
    else for(int i=0;i<3;++i) line(21,31+i*7,43-i*4,31+i*7,white,2);
}

struct AssetThumbnails::State
{
    ID3D11Device* device=nullptr; // renderer owns the device
    std::map<fs::path,Preview> cache;
    fs::path pending;
    fs::file_time_type pendingTime{};
    std::future<Image> job;
    int frame=0;
    bool started=false;
};
AssetThumbnails::AssetThumbnails():state(std::make_unique<State>()) {}
AssetThumbnails::~AssetThumbnails()=default;
void AssetThumbnails::SetDevice(ID3D11Device* device)
{
    if(state->device==device) return;
    state->cache.clear();
    state->device=device;
}
void AssetThumbnails::BeginFrame()
{
    auto& s=*state;
    ++s.frame; s.started=false;
    if(s.job.valid() && s.job.wait_for(std::chrono::seconds(0))==std::future_status::ready)
    {
        Image image=s.job.get();
        if(s.device && Modified(s.pending)==s.pendingTime)
        {
            Preview preview;
            preview.time=s.pendingTime; preview.dependency=image.dependency;
            preview.dependencyTime=image.dependencyTime; preview.animationOnly=image.animationOnly;
            preview.lastUsed=s.frame;
            Upload(s.device,image,preview);
            s.cache.insert_or_assign(s.pending,std::move(preview));
        }
        s.pending.clear();
    }
    // Evict only at the beginning of a new frame, never while a draw command
    // in the current frame may still reference an SRV.
    while(s.cache.size()>256)
    {
        auto oldest=std::min_element(s.cache.begin(),s.cache.end(),
            [](const auto& a,const auto& b){return a.second.lastUsed<b.second.lastUsed;});
        s.cache.erase(oldest);
    }
}
bool AssetThumbnails::Draw(ImDrawList* draw,const fs::path& path,const fs::path& root,
    AssetVisual& kind,ImVec2 min,ImVec2 max)
{
    auto& s=*state;
    if(!s.device || !HasPreview(kind)) return false;
    const auto time=Modified(path);
    auto it=s.cache.find(path);
    if(it!=s.cache.end() && (it->second.time!=time ||
        (!it->second.dependency.empty() && Modified(it->second.dependency)!=it->second.dependencyTime)))
    {
        s.cache.erase(it); it=s.cache.end();
    }
    if(it==s.cache.end() && !s.started && !s.job.valid())
    {
        s.started=true;
        const auto ext=Lower(path.extension().wstring());
        if(ext==L".dds")
        {
            Preview preview; preview.time=time; preview.lastUsed=s.frame;
            LoadDds(s.device,path,preview);
            it=s.cache.emplace(path,std::move(preview)).first;
        }
        else
        {
            try
            {
                s.pending=path; s.pendingTime=time;
                s.job=std::async(std::launch::async,[path,root,kind]{return Build(path,root,kind);});
            }
            catch (...) { s.pending.clear(); }
        }
    }
    if(it==s.cache.end()) return false;
    auto& preview=it->second;
    preview.lastUsed=s.frame;
    if(preview.animationOnly)
    {
        kind=AssetVisual::Animation;
        DrawAssetIcon(draw,min,max,kind);
        return true;
    }
    if(!preview.view.Get()) return false;
    const float scale=std::min((max.x-min.x)/preview.width,(max.y-min.y)/preview.height);
    const float w=preview.width*scale,h=preview.height*scale;
    const ImVec2 a((min.x+max.x-w)*.5f,(min.y+max.y-h)*.5f),b(a.x+w,a.y+h);
    // Checkerboard for images with transparency, neutral tile for models/materials.
    if(kind==AssetVisual::Texture || kind==AssetVisual::Skybox)
    {
        draw->AddRectFilled(a,b,IM_COL32(54,58,65,255));
        const float cell=8;
        for(int y=0;y*cell<h;++y) for(int x=0;x*cell<w;++x)
            if((x+y)%2==0) draw->AddRectFilled(ImVec2(a.x+x*cell,a.y+y*cell),
                ImVec2(std::min(b.x,a.x+(x+1)*cell),std::min(b.y,a.y+(y+1)*cell)),IM_COL32(77,81,87,255));
    }
    draw->AddImage((ImTextureID)(intptr_t)preview.view.Get(),a,b);
    return true;
}
