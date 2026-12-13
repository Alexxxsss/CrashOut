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
#include <cstdio>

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
    const char* SpeciesKind(int kind)
    {
        return kind==1?"Texture foliage":kind==2?"Tree mesh":"Mesh foliage";
    }
    std::string SpeciesName(const TerrainPlantSpecies& type)
    {
        return type.name.empty()?EditorPathText(fs::u8path(type.asset).stem()):type.name;
    }
    struct FoliageDialog
    {
        int selected=-1, editing=-1, removing=-1;
        TerrainPlantSpecies draft;
        char name[256]{};
        std::string error;
        void Open(int index,const TerrainPlantSpecies& type)
        {
            editing=index; draft=type; error.clear();
            std::snprintf(name,sizeof(name),"%s",type.name.c_str());
        }
    };
    void SpeciesControls(FoliageDialog& dialog)
    {
        auto& type=dialog.draft;
        ImGui::InputText("Name",dialog.name,sizeof(dialog.name));
        AssetField(type.kind==1?"Card texture":"Mesh (OBJ / FBX)",type.asset,type.kind!=1);
        if(type.kind!=1) AssetField("Diffuse texture (optional)",type.diffuse);
        ImGui::SeparatorText("Appearance");
        ImGui::ColorEdit3("Tint color",type.color.data());
        if(type.kind==1)
        {
            ImGui::Checkbox("Camera-facing billboard",&type.billboard);
            ImGui::Checkbox("Crossed planes",&type.crossPlanes);
            ImGui::SliderFloat("Ground color blend",&type.groundBlend,0,1,"%.2f");
            ImGui::SliderFloat("Alpha cutoff",&type.alphaCutoff,0,1,"%.2f");
        }
        else
        {
            ImGui::Checkbox("Cast shadows",&type.castShadows);
            if(type.kind==0) ImGui::Checkbox("Align to ground slope",&type.alignToGround);
        }
        ImGui::BeginDisabled(type.kind==1 && type.billboard);
        ImGui::Checkbox("Random rotation",&type.randomRotation);
        ImGui::EndDisabled();
        if(type.kind==1 && type.billboard) ImGui::TextDisabled("Billboards face the camera instead of using random yaw.");
        ImGui::DragFloat(type.kind==2?"Tree width":"Width multiplier",&type.width,.02f,.01f,100,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat(type.kind==2?"Tree height":"Height multiplier",&type.height,.02f,.01f,100,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Ground offset",&type.yOffset,.02f,-100,100,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Wind influence",&type.windInfluence,0,2,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("0 = rigid, 1 = full wind, 2 = twice the terrain wind.");
        ImGui::SeparatorText("Placement");
        ImGui::DragFloat("Spacing",&type.spacing,.1f,.1f,64,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        if(ImGui::DragFloat("Min scale",&type.minScale,.02f,.01f,100,"%.2f",ImGuiSliderFlags_AlwaysClamp))
            type.maxScale=(std::max)(type.minScale,type.maxScale);
        if(ImGui::DragFloat("Max scale",&type.maxScale,.02f,.01f,100,"%.2f",ImGuiSliderFlags_AlwaysClamp))
            type.minScale=(std::min)(type.minScale,type.maxScale);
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
    static FoliageDialog foliage;
    if(paint.targetScene!=&scene || paint.targetEntity!=entity)
    {
        paint.enabled=false; paint.targetScene=&scene; paint.targetEntity=entity;
        paint.brush.species=-1; foliage=FoliageDialog{};
    }
    bool changed=false, rebuild=false;
    auto setting=[&](bool edited){ if(edited){changed=true;rebuild=true;} };
    try
    {
        auto brushControls = [&]()
        {
            ImGui::Checkbox("Paint in Scene view",&paint.enabled);
            if(paint.enabled)
                ImGui::TextWrapped("Hold left mouse to paint. Release to save; Esc cancels the stroke.");
            else
                ImGui::TextDisabled("Enable painting to use the brush.");
            ImGui::DragFloat("Radius",&paint.brush.radius,.25f,.25f,256,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::DragFloat("Strength",&paint.brush.strength,.1f,.01f,50,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::SmallButton("Reset brush"))
            {
                paint.brush.radius=4; paint.brush.strength=3;
                paint.brush.flattenHeight=0; paint.brush.spacing=1;
                paint.brush.minPlantScale=.8f; paint.brush.maxPlantScale=1.2f;
            }
            changed|=AssetField("Brush mask (optional)",t.brushAsset,false,true);
            RefreshTerrainBrush(t.brushAsset);
            if(!paint.error.empty()) ImGui::TextWrapped("Brush error: %s",paint.error.c_str());
            if(!t.brushAsset.empty() && ImGui::SmallButton("Reload brush"))
            {
                paint.loadedMask.clear(); RefreshTerrainBrush(t.brushAsset);
            }
        };

        if(ImGui::BeginTabBar("TerrainTabs",ImGuiTabBarFlags_FittingPolicyScroll))
        {
            if(ImGui::BeginTabItem("Settings"))
            {
                // Settings is not a painting mode; avoid accidental viewport edits.
                paint.enabled=false;
                ImGui::TextDisabled("%d x %d chunks | %zu resident",t.chunksX,t.chunksZ,TerrainSystem::LoadedChunks(t));
                ImGui::SeparatorText("Terrain layout");
                setting(ImGui::SliderInt("Chunks X",&t.chunksX,1,TerrainMaxChunks));
                setting(ImGui::SliderInt("Chunks Z",&t.chunksZ,1,TerrainMaxChunks));
                ImGui::BeginDisabled(!t.samples.empty()||!t.plants.empty());
                setting(ImGui::DragFloat("Cell size",&t.cellSize,.05f,.25f,16,"%.2f",ImGuiSliderFlags_AlwaysClamp));
                ImGui::EndDisabled();
                ImGui::TextDisabled("Size: %.1f x %.1f local units",t.Width()*t.cellSize,t.Depth()*t.cellSize);
                ImGui::TextWrapped("Paint data is retained if terrain is resized. Cell size is locked after painting.");

                ImGui::SeparatorText("Rendering & streaming");
                changed|=ImGui::Checkbox("Auto chunk streaming",&t.autoStreaming);
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Load chunks around the active camera; off keeps all chunks loaded.");
                ImGui::BeginDisabled(!t.autoStreaming);
                ImGui::SliderInt("Load radius (chunks)",&t.loadRadius,0,16);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::EndDisabled();
                changed|=ImGui::Checkbox("Distance LOD",&t.lodEnabled);
                ImGui::BeginDisabled(!t.lodEnabled);
                ImGui::DragFloat("LOD distance",&t.lodDistance,1,1,4096,"%.0f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::EndDisabled();
                ImGui::DragFloat("Foliage distance",&t.foliageDistance,1,0,100000,"%.0f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Grass and mesh foliage range in world units. 0 = unlimited.");
                ImGui::DragFloat("Tree distance",&t.treeDistance,1,0,100000,"%.0f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Tree range in world units. 0 = unlimited.");
                changed|=ImGui::Checkbox("Cast shadows",&t.castShadows);
                ImGui::SeparatorText("Wind");
                changed|=ImGui::Checkbox("Enable wind",&t.wind.enabled);
                ImGui::BeginDisabled(!t.wind.enabled);
                ImGui::SliderFloat("Direction",&t.wind.direction,0,360,"%.0f deg",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::SliderFloat("Strength",&t.wind.strength,0,1,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::SliderFloat("Speed",&t.wind.speed,0,10,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::SliderFloat("Gusts",&t.wind.gust,0,1,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::EndDisabled();
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Terrain"))
            {
                paint.brush.tool=paint.sculptTool;
                ImGui::SeparatorText("Sculpt");
                const char* tools[]={"Raise","Lower","Smooth","Flatten"};
                int mode=int(paint.brush.tool);
                if(ImGui::Combo("Tool",&mode,tools,IM_ARRAYSIZE(tools))) paint.sculptTool=paint.brush.tool=TerrainTool(mode);
                if(paint.brush.tool==TerrainTool::Flatten)
                    ImGui::DragFloat("Target height",&paint.brush.flattenHeight,.1f,-256,256,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                ImGui::SeparatorText("Brush");
                brushControls();
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Texture"))
            {
                paint.brush.tool=TerrainTool::Texture;
                ImGui::SeparatorText("Texture layers");
                const char* labels[]={"1 - Base","2 - Layer","3 - Layer","4 - Layer"};
                ImGui::Combo("Paint layer",&paint.brush.layer,labels,4);
                for(int i=0;i<4;++i)
                {
                    ImGui::PushID(i);
                    setting(AssetField(labels[i],t.layers[i]));
                    auto size=t.TileSize(i);
                    if(ImGui::DragFloat2("Tile size X / Y",size.data(),.1f,.01f,8192,"%.2f",ImGuiSliderFlags_AlwaysClamp))
                        t.layerTileSizes[i]=size;
                    changed|=ImGui::IsItemDeactivatedAfterEdit();
                    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Terrain-local units per repeat. Y follows terrain Z.");
                    if(ImGui::SmallButton("Reset tile size")) {t.layerTileSizes[i]={4,4}; changed=true;}
                    ImGui::PopID();
                }
                ImGui::TextWrapped("Unassigned layers use fallback ground colors.");
                ImGui::SeparatorText("Paint brush");
                brushControls();
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Foliage"))
            {
                if(std::any_of(t.plantAssets.begin(),t.plantAssets.end(),[](const auto& a){return !a.empty();}))
                {
                    t.MigrateLegacySpecies(); changed=true; rebuild=true;
                }
                if(foliage.selected>=int(t.species.size())) foliage.selected=-1;
                bool erase=paint.foliageTool==TerrainTool::Erase;
                if(ImGui::Checkbox("Erase vegetation",&erase))
                    paint.foliageTool=erase?TerrainTool::Erase:TerrainTool::FoliageMesh;
                bool openSettings=false, openRemove=false;
                std::vector<size_t> counts(t.species.size());
                for(const auto& p:t.plants) if(p.species>=0 && size_t(p.species)<counts.size()) ++counts[p.species];
                for(int kind:{1,2,0})
                {
                    ImGui::PushID(kind);
                    ImGui::SeparatorText(SpeciesKind(kind));
                    if(ImGui::BeginListBox("##species",ImVec2(-1,ImGui::GetTextLineHeightWithSpacing()*3.5f)))
                    {
                        bool any=false;
                        for(int i=0;i<int(t.species.size());++i)
                        {
                            const auto& type=t.species[i]; if(type.kind!=kind) continue;
                            any=true; ImGui::PushID(i);
                            auto count=counts[i];
                            auto label=SpeciesName(type)+" ("+std::to_string(count)+")###entry";
                            if(ImGui::Selectable(label.c_str(),foliage.selected==i&&!erase))
                            {foliage.selected=i; erase=false;}
                            if(ImGui::BeginPopupContextItem("entry actions"))
                            {
                                if(ImGui::MenuItem("Edit")) {foliage.Open(i,type); openSettings=true;}
                                if(ImGui::MenuItem("Remove")) {foliage.removing=i; openRemove=true;}
                                ImGui::EndPopup();
                            }
                            ImGui::PopID();
                        }
                        if(!any) ImGui::TextDisabled("No entries");
                        ImGui::EndListBox();
                    }
                    ImGui::BeginDisabled(t.species.size()>=1024);
                    if(ImGui::Button("+ Add"))
                    {
                        TerrainPlantSpecies type; type.kind=kind;
                        type.windInfluence=kind==1?1.f:kind==2?.15f:.6f;
                        foliage.Open(-1,type); openSettings=true;
                    }
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                if(openSettings) ImGui::OpenPopup("Foliage settings");
                if(openRemove) ImGui::OpenPopup("Remove foliage");
                ImGui::SetNextWindowSize(ImVec2(480,0),ImGuiCond_Appearing);
                if(ImGui::BeginPopupModal("Foliage settings",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
                {
                    ImGui::TextUnformatted(SpeciesKind(foliage.draft.kind));
                    SpeciesControls(foliage);
                    ImGui::BeginDisabled(foliage.draft.asset.empty());
                    if(ImGui::Button(foliage.editing<0?"Create":"Apply"))
                    {
                        foliage.draft.name=foliage.name;
                        int index=foliage.editing;
                        bool ok=index<0?(index=t.AddSpecies(foliage.draft))>=0:t.EditSpecies(index,foliage.draft);
                        if(ok){changed=true; foliage.selected=index; erase=false; ImGui::CloseCurrentPopup();}
                        else foliage.error="Invalid foliage settings or the terrain entry limit was reached.";
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                    if(!foliage.error.empty()) ImGui::TextWrapped("%s",foliage.error.c_str());
                    if(!importError.empty()) ImGui::TextWrapped("%s",importError.c_str());
                    ImGui::EndPopup();
                }
                if(ImGui::BeginPopupModal("Remove foliage",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
                {
                    int i=foliage.removing;
                    if(i>=0 && i<int(t.species.size()))
                        ImGui::TextWrapped("Remove %s and every placement of this entry from the terrain?",SpeciesName(t.species[i]).c_str());
                    if(ImGui::Button("Remove all placements"))
                    {
                        if(t.RemoveSpecies(i))
                        {
                            changed=true;
                            if(foliage.selected==i) foliage.selected=-1;
                            else if(foliage.selected>i) --foliage.selected;
                        }
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
                paint.brush.species=foliage.selected;
                if(erase) paint.foliageTool=TerrainTool::Erase;
                else if(foliage.selected>=0) paint.foliageTool=TerrainTool(int(TerrainTool::FoliageMesh)+t.species[foliage.selected].kind);
                else paint.foliageTool=TerrainTool::FoliageMesh;
                paint.brush.tool=paint.foliageTool;
                ImGui::TextDisabled("%zu placements",t.plants.size());
                ImGui::SeparatorText("Paint brush");
                bool canPaint=erase||foliage.selected>=0;
                if(!canPaint){paint.enabled=false; ImGui::TextDisabled("Select a foliage entry to paint.");}
                ImGui::BeginDisabled(!canPaint);
                brushControls();
                ImGui::EndDisabled();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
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
