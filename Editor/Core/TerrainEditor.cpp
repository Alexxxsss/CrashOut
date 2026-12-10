#include "TerrainEditor.h"
#include "InspectorPanel/Inspector.h"
#include "Terrain/TerrainSystem.h"
#include "AssetDragDrop.h"
#include "Renderer/DXError.h"
#include "imgui.h"
#include <windows.h>
#include <commdlg.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <optional>

using namespace CrashOut;
namespace fs=std::filesystem;
using Microsoft::WRL::ComPtr;

TerrainPaintSettings& GetTerrainPaintSettings()
{
    static TerrainPaintSettings state;
    return state;
}
namespace
{
    std::string importError;
    TerrainBrushMask LoadMask(const fs::path& path)
    {
        ComPtr<IWICImagingFactory> factory;
        DX::Check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.GetAddressOf())));
        ComPtr<IWICBitmapDecoder> decoder;
        DX::Check(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,decoder.GetAddressOf()));
        ComPtr<IWICBitmapFrameDecode> frame; DX::Check(decoder->GetFrame(0,frame.GetAddressOf()));
        UINT w=0,h=0; DX::Check(frame->GetSize(&w,&h));
        if(!w||!h||w>4096||h>4096) throw std::runtime_error("Brush image must be between 1 and 4096 pixels per side");
        ComPtr<IWICFormatConverter> converter; DX::Check(factory->CreateFormatConverter(converter.GetAddressOf()));
        DX::Check(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
        std::vector<uint8_t> pixels(size_t(w)*h*4);
        DX::Check(converter->CopyPixels(nullptr,w*4,UINT(pixels.size()),pixels.data()));
        TerrainBrushMask mask; mask.width=w; mask.height=h; mask.values.resize(size_t(w)*h);
        for(size_t i=0;i<mask.values.size();++i)
            mask.values[i]=(pixels[4*i]*.2126f+pixels[4*i+1]*.7152f+pixels[4*i+2]*.0722f)/255.f*(pixels[4*i+3]/255.f);
        return mask;
    }
    std::optional<fs::path> ChooseFile(const wchar_t* filter)
    {
        wchar_t file[32768]{};
        OPENFILENAMEW dialog{}; dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=static_cast<HWND>(ImGui::GetWindowViewport()->PlatformHandleRaw);
        dialog.lpstrFile=file; dialog.nMaxFile=32768; dialog.lpstrFilter=filter;
        auto initial=EditorProjectRoot()/L"Assets"; dialog.lpstrInitialDir=initial.c_str();
        dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
        if(!GetOpenFileNameW(&dialog)) return {};
        return fs::path(file);
    }
    bool AssetField(const char* label,std::string& path,bool mesh=false,bool brush=false)
    {
        ImGui::PushID(label);
        struct PopId { ~PopId(){ImGui::PopID();} } pop;
        ImGui::TextUnformatted(label);
        bool changed=false;
        auto button=(path.empty()?std::string("Select / drop asset..."):path)+"###asset";
        if(ImGui::Button(button.c_str(),ImVec2(-1,0)))
        {
            importError.clear();
            try
            {
            const wchar_t* filter=mesh?L"Models (*.obj;*.fbx)\0*.obj;*.fbx\0":
                brush?L"Brush images (*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff)\0*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff\0":
                L"Textures (*.png;*.jpg;*.jpeg;*.bmp;*.dds;*.tif;*.tiff)\0*.png;*.jpg;*.jpeg;*.bmp;*.dds;*.tif;*.tiff\0";
            if(auto chosen=ChooseFile(filter))
            {
                auto source=fs::weakly_canonical(*chosen);
                auto root=fs::weakly_canonical(EditorProjectRoot());
                auto relative=source.lexically_relative(root);
                if(relative.empty()||relative.has_root_path()||*relative.begin()!=L"Assets")
                {
                    // Import external files without ever replacing an existing asset.
                    auto dir=root/L"Assets"/L"Terrain"/(brush?L"Brushes":mesh?L"Models":L"Textures");
                    fs::create_directories(dir);
                    auto target=dir/source.filename();
                    for(int i=1;fs::exists(target);++i)
                        target=dir/(source.stem().wstring()+L"_"+std::to_wstring(i)+source.extension().wstring());
                    fs::copy_file(source,target);
                    relative=target.lexically_relative(root);
                }
                path=EditorPathText(relative); changed=true;
            }
            } catch(const std::exception& e){importError=e.what();}
        }
        auto dropped=mesh?AcceptAsset({L".obj",L".fbx"}):
            brush?AcceptAsset({L".png",L".jpg",L".jpeg",L".bmp",L".tif",L".tiff"}):
            AcceptAsset({L".png",L".jpg",L".jpeg",L".bmp",L".dds",L".tif",L".tiff"});
        if(dropped){path=*dropped;changed=true;}
        if(!path.empty() && ImGui::SmallButton("Clear")){path.clear();changed=true;}
        return changed;
    }
}
void RefreshTerrainBrush(const std::string& path)
{
    auto& paint=GetTerrainPaintSettings();
    if(path!=paint.loadedMask)
    {
        paint.loadedMask=path; paint.mask={}; paint.error.clear();
        if(!path.empty())
            try{paint.mask=LoadMask(EditorProjectRoot()/fs::u8path(path));}
            catch(const std::exception& e){paint.error=e.what();}
    }
    paint.brush.mask=paint.mask.values.empty()?nullptr:&paint.mask;
}

void DrawTerrainComponent(Entity entity,Scene& scene,Inspector& inspector)
{
    auto& t=*scene.GetRegistry().GetComponent<TerrainComponent>(entity);
    auto& paint=GetTerrainPaintSettings();
    bool changed=false, rebuild=false;
    auto setting=[&](bool edited){ if(edited){changed=true;rebuild=true;} };
    try
    {
        ImGui::TextDisabled("%d x %d chunks | %zu resident",t.chunksX,t.chunksZ,TerrainSystem::LoadedChunks(t));
        changed|=ImGui::Checkbox("Auto chunk streaming",&t.autoStreaming);
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Load chunks around the active camera; release distant meshes automatically. Off keeps all chunks loaded.");
        ImGui::BeginDisabled(!t.autoStreaming);
        ImGui::SliderInt("Load radius (chunks)",&t.loadRadius,0,16);
        changed|=ImGui::IsItemDeactivatedAfterEdit();
        ImGui::EndDisabled();
        changed|=ImGui::Checkbox("Distance LOD",&t.lodEnabled);
        ImGui::BeginDisabled(!t.lodEnabled);
        ImGui::DragFloat("LOD distance",&t.lodDistance,1,1,4096,"%.0f",ImGuiSliderFlags_AlwaysClamp);
        changed|=ImGui::IsItemDeactivatedAfterEdit();
        ImGui::EndDisabled();
        changed|=ImGui::Checkbox("Cast shadows",&t.castShadows);
        if(ImGui::TreeNode("Terrain layout"))
        {
            // Resizing hides out-of-bounds paint rather than destroying it.
            setting(ImGui::SliderInt("Chunks X",&t.chunksX,1,TerrainMaxChunks));
            setting(ImGui::SliderInt("Chunks Z",&t.chunksZ,1,TerrainMaxChunks));
            // Altering spacing after scattering would change placement relative to sculpting.
            ImGui::BeginDisabled(!t.samples.empty()||!t.plants.empty());
            setting(ImGui::DragFloat("Cell size",&t.cellSize,.05f,.25f,16,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ImGui::EndDisabled();
            ImGui::TextDisabled("Paint data is retained if terrain is resized.");
            ImGui::TreePop();
        }
        ImGui::SeparatorText("Paint");
        ImGui::Checkbox("Paint in Scene view",&paint.enabled);
        if(paint.enabled) ImGui::TextWrapped("Hold left mouse to paint. Release to save; Esc cancels the stroke. Disable Paint to move the entity.");
        const char* tools[]={"Raise","Lower","Smooth","Flatten","Texture","Foliage mesh","Foliage texture","Tree","Erase vegetation"};
        int mode=int(paint.brush.tool);
        if(ImGui::Combo("Tool",&mode,tools,IM_ARRAYSIZE(tools))) paint.brush.tool=TerrainTool(mode);
        ImGui::DragFloat("Radius",&paint.brush.radius,.25f,.25f,256,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Strength",&paint.brush.strength,.1f,.01f,50,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        if(paint.brush.tool==TerrainTool::Flatten)
            ImGui::DragFloat("Target height",&paint.brush.flattenHeight,.1f,-256,256,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        if(paint.brush.tool>=TerrainTool::FoliageMesh && paint.brush.tool<=TerrainTool::Tree)
            ImGui::DragFloat("Plant spacing",&paint.brush.spacing,.1f,.1f,64,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        changed|=AssetField("Brush mask (optional)",t.brushAsset,false,true);
        RefreshTerrainBrush(t.brushAsset);
        if(!paint.error.empty()) ImGui::TextWrapped("Brush error: %s",paint.error.c_str());
        if(!t.brushAsset.empty() && ImGui::SmallButton("Reload brush")) { paint.loadedMask.clear(); RefreshTerrainBrush(t.brushAsset); }
        if(ImGui::TreeNodeEx("Texture layers",paint.brush.tool==TerrainTool::Texture?ImGuiTreeNodeFlags_DefaultOpen:0))
        {
            const char* labels[]={"1 - Base","2 - Layer","3 - Layer","4 - Layer"};
            ImGui::Combo("Paint layer",&paint.brush.layer,labels,4);
            int tiling=int(t.textureTiling);
            if(ImGui::SliderInt("Repeats per chunk",&tiling,1,64)){t.textureTiling=float(tiling);setting(true);}
            for(int i=0;i<4;++i) setting(AssetField(labels[i],t.layers[i]));
            ImGui::TextDisabled("Unassigned layers use fallback ground colors.");
            ImGui::TreePop();
        }
        if(ImGui::TreeNodeEx("Vegetation assets",paint.brush.tool>=TerrainTool::FoliageMesh?ImGuiTreeNodeFlags_DefaultOpen:0))
        {
            changed|=AssetField("Foliage mesh",t.plantAssets[0],true);
            changed|=AssetField("Foliage diffuse (optional)",t.plantTextures[0]);
            changed|=AssetField("Foliage card texture",t.plantAssets[1]);
            changed|=AssetField("Tree mesh",t.plantAssets[2],true);
            changed|=AssetField("Tree diffuse (optional)",t.plantTextures[2]);
            ImGui::TextWrapped("%zu placements. Select another asset to paint a new species; earlier plants stay intact. Cards use texture alpha.",t.plants.size());
            ImGui::TreePop();
        }
        if(!importError.empty())
        {
            ImGui::TextWrapped("Import error: %s",importError.c_str());
            if(ImGui::SmallButton("Dismiss import error")) importError.clear();
        }
        if(!TerrainSystem::Error(t).empty())
        {
            ImGui::TextWrapped("Terrain asset error: %s",TerrainSystem::Error(t).c_str());
            if(ImGui::SmallButton("Retry terrain assets")) t.Touch();
        }
    }
    catch(const std::exception& e){ ImGui::TextWrapped("Terrain error: %s",e.what()); }
    if(rebuild) t.Touch();
    if(changed) inspector.SaveInspector(scene);
}
