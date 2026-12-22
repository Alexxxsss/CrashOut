#include "TerrainEditor.h"
#include "EditorTheme.h"
#include "InspectorPanel/Inspector.h"
#include "Terrain/TerrainSystem.h"
#include "AssetDragDrop.h"
#include "Renderer/DXError.h"
#include <imgui.h>
#include <windows.h>
#include <commdlg.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <optional>
#include <cstdio>
#include <random>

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
    void PeekImageSize(const fs::path& path, uint32_t& outW, uint32_t& outH)
    {
        ComPtr<IWICImagingFactory> factory;
        DX::Check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.GetAddressOf())));
        ComPtr<IWICBitmapDecoder> decoder;
        DX::Check(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,decoder.GetAddressOf()));
        ComPtr<IWICBitmapFrameDecode> frame; DX::Check(decoder->GetFrame(0,frame.GetAddressOf()));
        UINT w=0,h=0; DX::Check(frame->GetSize(&w,&h));
        if(!w||!h) throw std::runtime_error("Invalid image dimensions");
        outW=w; outH=h;
    }
    // Supports huge heightmaps (8K, 16K, 32K+) safely by scaling via WIC straight into
    // at most 2049 px per side (matching TerrainData's max 16x128+1 sample grid) and
    // preserving full 16-bit precision when the source is a 16-bit grayscale image.
    TerrainBrushMask LoadHeightmapImage(const fs::path& path, uint32_t maxDim = 2049)
    {
        ComPtr<IWICImagingFactory> factory;
        DX::Check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.GetAddressOf())));
        ComPtr<IWICBitmapDecoder> decoder;
        DX::Check(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,decoder.GetAddressOf()));
        ComPtr<IWICBitmapFrameDecode> frame; DX::Check(decoder->GetFrame(0,frame.GetAddressOf()));
        UINT srcW=0,srcH=0; DX::Check(frame->GetSize(&srcW,&srcH));
        if(!srcW||!srcH) throw std::runtime_error("Heightmap image has invalid dimensions");

        WICPixelFormatGUID srcFormat{};
        frame->GetPixelFormat(&srcFormat);
        const bool is16BitGray = IsEqualGUID(srcFormat, GUID_WICPixelFormat16bppGray) != FALSE;

        UINT dstW=srcW, dstH=srcH;
        const UINT largest=(std::max)(srcW, srcH);
        ComPtr<IWICBitmapSource> source;
        if(largest > maxDim)
        {
            const double scale = static_cast<double>(maxDim) / static_cast<double>(largest);
            dstW = (std::max)(1u, static_cast<UINT>(std::llround(srcW * scale)));
            dstH = (std::max)(1u, static_cast<UINT>(std::llround(srcH * scale)));
            ComPtr<IWICBitmapScaler> scaler;
            DX::Check(factory->CreateBitmapScaler(scaler.GetAddressOf()));
            DX::Check(scaler->Initialize(frame.Get(), dstW, dstH, WICBitmapInterpolationModeFant));
            source = scaler;
        }
        else
        {
            source = frame;
        }

        TerrainBrushMask result;
        result.width = dstW;
        result.height = dstH;
        result.values.resize(static_cast<size_t>(dstW) * dstH);

        ComPtr<IWICFormatConverter> converter;
        DX::Check(factory->CreateFormatConverter(converter.GetAddressOf()));
        if(is16BitGray)
        {
            DX::Check(converter->Initialize(source.Get(), GUID_WICPixelFormat16bppGray, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
            std::vector<uint16_t> pixels(static_cast<size_t>(dstW) * dstH);
            DX::Check(converter->CopyPixels(nullptr, dstW * 2, static_cast<UINT>(pixels.size() * 2), reinterpret_cast<BYTE*>(pixels.data())));
            for(size_t i = 0; i < result.values.size(); ++i)
            {
                result.values[i] = static_cast<float>(pixels[i]) / 65535.0f;
            }
        }
        else
        {
            DX::Check(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
            std::vector<uint8_t> pixels(static_cast<size_t>(dstW) * dstH * 4);
            DX::Check(converter->CopyPixels(nullptr, dstW * 4, static_cast<UINT>(pixels.size()), pixels.data()));
            for(size_t i = 0; i < result.values.size(); ++i)
            {
                result.values[i] = (pixels[4*i] * 0.2126f + pixels[4*i+1] * 0.7152f + pixels[4*i+2] * 0.0722f) / 255.0f;
            }
        }
        return result;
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
    bool AssetField(const char* label,std::string& path,bool mesh=false,bool brush=false,bool material=false)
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
                material?L"Materials and textures (*.material;*.png;*.jpg;*.jpeg;*.bmp;*.dds;*.tif;*.tiff)\0*.material;*.png;*.jpg;*.jpeg;*.bmp;*.dds;*.tif;*.tiff\0":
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
            material?AcceptAsset({L".material",L".png",L".jpg",L".jpeg",L".bmp",L".dds",L".tif",L".tiff"}):
            AcceptAsset({L".png",L".jpg",L".jpeg",L".bmp",L".dds",L".tif",L".tiff"});
        if(dropped){path=*dropped;changed=true;}
        if(!path.empty() && ImGui::SmallButton("Clear")){path.clear();changed=true;}
        return changed;
    }
    bool ResolutionCombo(const char* label,int& resolution)
    {
        const char* options[]={"16 x 16","32 x 32","64 x 64","128 x 128"};
        int selected=0;
        for(int i=0;i<int(TerrainResolutionOptions.size());++i)
            if(TerrainResolutionOptions[i]==resolution) selected=i;
        if(!ImGui::Combo(label,&selected,options,IM_ARRAYSIZE(options))) return false;
        resolution=TerrainResolutionOptions[selected];
        return true;
    }
    const char* BaseModeName(TerrainBaseMode mode)
    {
        switch(mode)
        {
        case TerrainBaseMode::Height:
        {
            return "Height based texture";
        }
        case TerrainBaseMode::HeightAndSteepness:
        {
            return "Height and steepness based texture";
        }
        default:
        {
            return "One base texture";
        }
        }
    }
    std::string TextureName(const TerrainTexture& layer,const char* fallback="Choose a texture")
    {
        if(!layer.name.empty()) return layer.name;
        if(!layer.asset.empty()) return EditorPathText(fs::u8path(layer.asset).stem());
        return fallback;
    }
    void TextureControls(TerrainTexture& layer,const TerrainData& t,bool allowMaterial=false)
    {
        AssetField(allowMaterial?"Material / texture":"Texture",layer.asset,false,false,allowMaterial);
        auto size=layer.tileSize;
        if(size[0]<=0||size[1]<=0)
            size={TerrainCells*t.cellSize/t.textureTiling,TerrainCells*t.cellSize/t.textureTiling};
        if(ImGui::DragFloat2("Tile size X / Y",size.data(),.1f,.01f,8192,"%.2f",ImGuiSliderFlags_AlwaysClamp))
            layer.tileSize=size;
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("Terrain-local units per repeat. Y follows terrain Z.");
        if(ImGui::SmallButton("Reset tile size")) layer.tileSize={4,4};
    }
    struct TextureDialog
    {
        int selected=-1, editing=-1, removing=-1, ruleSelected=-1;
        bool erase=false;
        TerrainTexture paintDraft;
        TerrainBaseSettings baseDraft;
        char name[256]{};
        std::string error;
        void OpenPaint(int index,const TerrainTexture& texture)
        {
            editing=index; paintDraft=texture; error.clear();
            std::snprintf(name,sizeof(name),"%s",texture.name.c_str());
        }
    };

    void BaseTextureControls(TextureDialog& dialog,const TerrainData& t)
    {
        auto& draft=dialog.baseDraft;
        const char* modes[]={"One base texture","Height based texture","Height and steepness based texture"};
        int mode=int(draft.mode);
        if(ImGui::Combo("Base texture mode",&mode,modes,IM_ARRAYSIZE(modes))) draft.mode=TerrainBaseMode(mode);
        ImGui::Separator();
        if(draft.mode==TerrainBaseMode::Single)
        {
            TextureControls(draft.single,t);
            return;
        }

        ImGui::TextWrapped("The first matching material is used. Unmatched areas use the default ground color.");
        if(ImGui::BeginListBox("##base_rules",ImVec2(-1,ImGui::GetTextLineHeightWithSpacing()*4.5f)))
        {
            for(int i=0;i<int(draft.rules.size());++i)
            {
                ImGui::PushID(i);
                const auto& rule=draft.rules[i];
                auto label=TextureName(rule.texture,"New material")+"###rule";
                if(ImGui::Selectable(label.c_str(),dialog.ruleSelected==i)) dialog.ruleSelected=i;
                ImGui::PopID();
            }
            if(draft.rules.empty()) ImGui::TextDisabled("No materials");
            ImGui::EndListBox();
        }
        ImGui::BeginDisabled(draft.rules.size()>=TerrainMaxBaseRules);
        if(ImGui::Button("+ Add material"))
        {
            draft.rules.emplace_back(); dialog.ruleSelected=int(draft.rules.size())-1;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        const bool valid=dialog.ruleSelected>=0&&dialog.ruleSelected<int(draft.rules.size());
        ImGui::BeginDisabled(!valid);
        if(ImGui::Button("Remove material")&&valid)
        {
            draft.rules.erase(draft.rules.begin()+dialog.ruleSelected);
            dialog.ruleSelected=(std::min)(dialog.ruleSelected,int(draft.rules.size())-1);
        }
        ImGui::EndDisabled();
        if(dialog.ruleSelected>=0&&dialog.ruleSelected<int(draft.rules.size()))
        {
            int index=dialog.ruleSelected;
            ImGui::BeginDisabled(index==0);
            if(ImGui::SmallButton("Move up")&&index>0)
            {
                std::swap(draft.rules[index],draft.rules[index-1]); --dialog.ruleSelected;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            index=dialog.ruleSelected;
            ImGui::BeginDisabled(index+1>=int(draft.rules.size()));
            if(ImGui::SmallButton("Move down")&&index+1<int(draft.rules.size()))
            {
                std::swap(draft.rules[index],draft.rules[index+1]); ++dialog.ruleSelected;
            }
            ImGui::EndDisabled();

            auto& rule=draft.rules[dialog.ruleSelected];
            ImGui::SeparatorText("Selected material");
            TextureControls(rule.texture,t,true);
            if(ImGui::DragFloat("Min height",&rule.minHeight,.25f,-256,256,"%.2f",ImGuiSliderFlags_AlwaysClamp))
                rule.maxHeight=(std::max)(rule.minHeight,rule.maxHeight);
            if(ImGui::DragFloat("Max height",&rule.maxHeight,.25f,-256,256,"%.2f",ImGuiSliderFlags_AlwaysClamp))
                rule.minHeight=(std::min)(rule.minHeight,rule.maxHeight);
            if(draft.mode==TerrainBaseMode::HeightAndSteepness)
            {
                if(ImGui::DragFloat("Min steepness",&rule.minSteepness,.25f,0,90,"%.1f deg",ImGuiSliderFlags_AlwaysClamp))
                    rule.maxSteepness=(std::max)(rule.minSteepness,rule.maxSteepness);
                if(ImGui::DragFloat("Max steepness",&rule.maxSteepness,.25f,0,90,"%.1f deg",ImGuiSliderFlags_AlwaysClamp))
                    rule.minSteepness=(std::min)(rule.minSteepness,rule.maxSteepness);
                ImGui::TextDisabled("0 deg = flat, 90 deg = vertical");
            }
        }
        ImGui::TextDisabled("%zu / %d materials",draft.rules.size(),TerrainMaxBaseRules);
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
            ImGui::SliderFloat("Alpha cutoff",&type.alphaCutoff,0.f,1.f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("0 = disabled. Try 0.45 for a diffuse texture with alpha. Cuts out shadows and renders both sides. The diffuse texture must be assigned.");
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
        ImGui::Checkbox("Auto place",&type.autoPlace);
        if(ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Automatically place this foliage using height and angle rules. Disables manual brush painting.");
        }
        ImGui::DragFloat("Spacing",&type.spacing,.1f,.1f,64,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        if(ImGui::DragFloat("Min scale",&type.minScale,.02f,.01f,100,"%.2f",ImGuiSliderFlags_AlwaysClamp))
            type.maxScale=(std::max)(type.minScale,type.maxScale);
        if(ImGui::DragFloat("Max scale",&type.maxScale,.02f,.01f,100,"%.2f",ImGuiSliderFlags_AlwaysClamp))
            type.minScale=(std::min)(type.minScale,type.maxScale);
        if(type.autoPlace)
        {
            ImGui::SeparatorText("Auto-Place Settings");
            const char* placeModes[]={"Height based","Height and steepness"};
            int placeMode=static_cast<int>(type.autoPlaceMode);
            if(ImGui::Combo("Placement mode",&placeMode,placeModes,IM_ARRAYSIZE(placeModes)))
            {
                type.autoPlaceMode=static_cast<TerrainFoliagePlaceMode>(placeMode);
            }
            if(ImGui::DragFloat("Min height",&type.autoMinHeight,.25f,-256.f,256.f,"%.2f",ImGuiSliderFlags_AlwaysClamp))
            {
                type.autoMaxHeight=(std::max)(type.autoMinHeight,type.autoMaxHeight);
            }
            if(ImGui::DragFloat("Max height",&type.autoMaxHeight,.25f,-256.f,256.f,"%.2f",ImGuiSliderFlags_AlwaysClamp))
            {
                type.autoMinHeight=(std::min)(type.autoMinHeight,type.autoMaxHeight);
            }
            if(type.autoPlaceMode==TerrainFoliagePlaceMode::HeightAndSteepness)
            {
                if(ImGui::DragFloat("Min steepness",&type.autoMinSteepness,.25f,0.f,90.f,"%.1f deg",ImGuiSliderFlags_AlwaysClamp))
                {
                    type.autoMaxSteepness=(std::max)(type.autoMinSteepness,type.autoMaxSteepness);
                }
                if(ImGui::DragFloat("Max steepness",&type.autoMaxSteepness,.25f,0.f,90.f,"%.1f deg",ImGuiSliderFlags_AlwaysClamp))
                {
                    type.autoMinSteepness=(std::min)(type.autoMinSteepness,type.autoMaxSteepness);
                }
            }
            ImGui::DragFloat("Density",&type.autoDensity,.05f,0.f,10.f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Spawns per spacing cell. Values above 1.0 pack multiple jittered plants into each cell.");
            }
            int seedValue=static_cast<int>(type.autoSeed);
            if(ImGui::InputInt("Seed",&seedValue))
            {
                type.autoSeed=static_cast<uint32_t>(seedValue);
            }
            ImGui::SameLine();
            if(ImGui::SmallButton("Random"))
            {
                static std::random_device device;
                type.autoSeed=device();
            }
            ImGui::TextDisabled("Manual brush painting is disabled while Auto place is enabled.");
        }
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
    static TextureDialog textures;
    static int pendingHeightResolution=TerrainCells,pendingTextureResolution=TerrainCells;
    if(paint.targetScene!=&scene || paint.targetEntity!=entity)
    {
        paint.enabled=false; paint.targetScene=&scene; paint.targetEntity=entity;
        paint.brush.species=-1; foliage=FoliageDialog{}; textures=TextureDialog{};
    }
    bool changed=false, rebuild=false;
    auto setting=[&](bool edited)
    {
        if(edited) rebuild=true;
        // A live drag can update preview geometry many times but constitutes
        // one undoable settings change when released.
        changed|=ImGui::IsItemDeactivatedAfterEdit() || (edited && !ImGui::IsItemActive());
    };
    try
    {
        auto brushControls = [&]()
        {
            ImGui::Checkbox("Paint in Scene view",&paint.enabled);
            if(paint.enabled)
                ImGui::TextWrapped("Hold left mouse to paint. Release to finish the stroke; Esc cancels it. Ctrl+S saves.");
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
                ImGui::BeginDisabled(!t.samples.empty()||!t.textureSamples.empty()||!t.plants.empty());
                setting(ImGui::DragFloat("Cell size",&t.cellSize,.05f,.25f,16,"%.2f",ImGuiSliderFlags_AlwaysClamp));
                ImGui::EndDisabled();
                ImGui::TextDisabled("Size: %.1f x %.1f local units",t.LocalWidth(),t.LocalDepth());
                ImGui::TextWrapped("Paint data is retained if terrain is resized. Cell size is locked after painting.");

                // Import Heightmap tool (defaults to built-in Earth heightmap with auto-smoothing & auto-chunking).
                static std::string hmPath; // empty = built-in Earth default
                static float hmSizeX = 256.0f;
                static float hmMinHeight = -4.0f;
                static float hmMaxHeight = 36.0f;
                static bool hmAutoSmooth = true;
                static int hmSmoothPasses = 2;
                static bool hmAutoChunk = true;
                static bool hmFlipX = false;
                static bool hmFlipY = true;
                static uint32_t hmPreviewW = 512;
                static uint32_t hmPreviewH = 256;
                static std::string hmError;

                if(ImGui::Button("Import Heightmap", ImVec2(-1.0f, 0.0f)))
                {
                    hmError.clear();
                    if(hmPath.empty())
                    {
                        hmPreviewW = 512;
                        hmPreviewH = 256;
                    }
                    ImGui::OpenPopup("Import Heightmap");
                }
                if(ImGui::BeginPopupModal("Import Heightmap", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
                {
                    ImGui::TextUnformatted("Heightmap Source");
                    const std::string srcLabel = hmPath.empty()
                        ? "Built-in: Earth (default)###hm_src"
                        : (fs::u8path(hmPath).filename().string() + "###hm_src");
                    if(ImGui::Button(srcLabel.c_str(), ImVec2(320.0f, 0.0f)))
                    {
                        hmError.clear();
                        if(auto chosen = ChooseFile(L"Images (*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif)\0*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif\0"))
                        {
                            try
                            {
                                PeekImageSize(*chosen, hmPreviewW, hmPreviewH);
                                const auto u8 = chosen->generic_u8string();
                                hmPath.assign(u8.begin(), u8.end());
                            }
                            catch(const std::exception& e)
                            {
                                hmError = e.what();
                            }
                        }
                    }
                    if(auto dropped = AcceptAsset({L".png", L".jpg", L".jpeg", L".bmp", L".tif", L".tiff", L".gif"}))
                    {
                        hmError.clear();
                        try
                        {
                            const auto full = EditorProjectRoot() / fs::u8path(*dropped);
                            PeekImageSize(full, hmPreviewW, hmPreviewH);
                            const auto g = full.generic_u8string();
                            hmPath.assign(g.begin(), g.end());
                        }
                        catch(const std::exception& e)
                        {
                            hmError = e.what();
                        }
                    }
                    if(ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                    {
                        ImGui::SetTooltip("Click to browse or drop an image asset here.");
                    }
                    if(!hmPath.empty())
                    {
                        ImGui::SameLine();
                        if(ImGui::SmallButton("Use Earth"))
                        {
                            hmPath.clear();
                            hmPreviewW = 512;
                            hmPreviewH = 256;
                            hmError.clear();
                        }
                    }

                    ImGui::Spacing();
                    ImGui::DragFloat("Map X Size", &hmSizeX, 2.0f, 8.0f, 8192.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::DragFloat("Min Height", &hmMinHeight, 0.5f, -256.0f, 256.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::DragFloat("Max Height", &hmMaxHeight, 0.5f, -256.0f, 256.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::Checkbox("Auto smooth", &hmAutoSmooth);
                    if(ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                    {
                        ImGui::SetTooltip("Smooths low-quality or 8-bit heightmaps with separable Gaussian filtering and Hermite interpolation.");
                    }
                    if(hmAutoSmooth)
                    {
                        ImGui::Indent(14.0f);
                        ImGui::SliderInt("Smooth passes", &hmSmoothPasses, 1, 6);
                        ImGui::Unindent(14.0f);
                    }
                    ImGui::Checkbox("Auto chunk landscape", &hmAutoChunk);
                    ImGui::Checkbox("Mirror X", &hmFlipX);
                    ImGui::SameLine();
                    ImGui::Checkbox("Mirror Y", &hmFlipY);

                    int estCx = t.chunksX;
                    int estCz = t.chunksZ;
                    float estCell = t.cellSize;
                    if(hmAutoChunk)
                    {
                        TerrainData::ComputeAutoChunking(hmSizeX, hmPreviewW, hmPreviewH, estCx, estCz, estCell);
                    }
                    const float estW = static_cast<float>(estCx * TerrainCells) * estCell;
                    const float estD = static_cast<float>(estCz * TerrainCells) * estCell;
                    ImGui::Spacing();
                    ImGui::TextDisabled("Preview: %.0f x %.0f units  |  %d x %d chunks (cell %.2f)",
                        estW, estD, estCx, estCz, estCell);
                    ImGui::TextDisabled("Source: %u x %u px", hmPreviewW, hmPreviewH);
                    if(!hmError.empty())
                    {
                        ImGui::TextColored(EditorTheme::Colors::STOP_RED, "%s", hmError.c_str());
                    }

                    ImGui::Spacing();
                    if(ImGui::Button("Import", ImVec2(110.0f, 0.0f)))
                    {
                        const std::string chosenPath = hmPath;
                        TerrainHeightmapImport job;
                        job.sizeX = hmSizeX;
                        job.minHeight = hmMinHeight;
                        job.maxHeight = hmMaxHeight;
                        job.autoSmooth = hmAutoSmooth;
                        job.smoothPasses = hmSmoothPasses;
                        job.autoChunk = hmAutoChunk;
                        job.flipX = hmFlipX;
                        job.flipY = hmFlipY;

                        auto draft = std::make_shared<TerrainData>(static_cast<const TerrainData&>(t));
                        auto errorOut = std::make_shared<std::string>();
                        auto* scenePtr = &scene;
                        auto* inspectorPtr = &inspector;

                        EditorTheme::RunAsyncBusy(
                            "Importing Heightmap...",
                            chosenPath.empty()
                                ? "Generating Earth heightmap, smoothing, and chunking..."
                                : "Decoding heightmap, smoothing, and chunking...",
                            [draft, job, chosenPath, errorOut]() mutable
                            {
                                try
                                {
                                    if(chosenPath.empty())
                                    {
                                        job.width = 512;
                                        job.height = 256;
                                        job.values = TerrainData::BuildEarthHeightmap(job.width, job.height);
                                    }
                                    else
                                    {
                                        const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                                        const uint32_t maxDim = static_cast<uint32_t>((std::max)(256, TerrainMaxChunks * draft->heightResolution + 1));
                                        const auto mask = LoadHeightmapImage(fs::u8path(chosenPath), maxDim);
                                        if(SUCCEEDED(comHr))
                                        {
                                            CoUninitialize();
                                        }
                                        job.width = mask.width;
                                        job.height = mask.height;
                                        job.values = mask.values;
                                    }
                                    draft->ImportHeightmap(job);
                                }
                                catch(const std::exception& e)
                                {
                                    *errorOut = e.what();
                                }
                            },
                            [scenePtr, inspectorPtr, entity, draft, errorOut]()
                            {
                                if(!errorOut->empty())
                                {
                                    hmError = *errorOut;
                                    return;
                                }
                                if(auto* live = scenePtr->GetRegistry().GetComponent<TerrainComponent>(entity))
                                {
                                    static_cast<TerrainData&>(*live) = std::move(*draft);
                                    inspectorPtr->SaveInspector(*scenePtr, entity, true);
                                }
                            });
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("Cancel", ImVec2(90.0f, 0.0f)))
                    {
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }

                ImGui::SeparatorText("Resolution");
                int heightResolution=t.heightResolution,textureResolution=t.textureResolution;
                bool resolutionEdited=ResolutionCombo("Height resolution",heightResolution);
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Heightfield cells per chunk. Higher values allow finer sculpting.");
                resolutionEdited|=ResolutionCombo("Texture resolution",textureResolution);
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Texture-paint cells per chunk. Higher values allow finer paint and base rule coverage.");
                ImGui::TextDisabled("Heightmap: %d x %d samples",t.Width()+1,t.Depth()+1);
                ImGui::TextDisabled("Texture map: %d x %d samples",t.TextureWidth()+1,t.TextureDepth()+1);
                ImGui::TextWrapped("Resolution is per chunk; the terrain keeps its size. Higher values use more memory.");

                if(resolutionEdited)
                {
                    if((heightResolution<t.heightResolution||textureResolution<t.textureResolution) &&
                        (!t.samples.empty()||!t.textureSamples.empty()))
                    {
                        pendingHeightResolution=heightResolution; pendingTextureResolution=textureResolution;
                        ImGui::OpenPopup("Reduce terrain resolution?");
                    }
                    else if(t.SetResolutions(heightResolution,textureResolution)) changed=true;
                }
                if(ImGui::BeginPopupModal("Reduce terrain resolution?",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
                {
                    ImGui::TextWrapped("The terrain will keep its size, but fine sculpting or painted details may be lost.");
                    if(ImGui::Button("Reduce resolution"))
                    {
                        if(t.SetResolutions(pendingHeightResolution,pendingTextureResolution)) changed=true;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }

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

                ImGui::SeparatorText("Water");
                changed|=ImGui::Checkbox("Enable water",&t.water.enabled);
                ImGui::BeginDisabled(!t.water.enabled);
                ImGui::DragFloat("Water level",&t.water.level,0.25f,-512.0f,512.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Everything below this local Y height is covered by water.");
                changed|=ImGui::Checkbox("Extend water",&t.water.extendWater);
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Extend the water plane beyond the landscape border.");
                ImGui::BeginDisabled(!t.water.extendWater);
                ImGui::DragFloat("Extend range",&t.water.extendRange,2.0f,0.0f,10000.0f,"%.0f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Distance in world units to extend past each border of the terrain.");
                ImGui::EndDisabled();

                int styleIdx = std::clamp(static_cast<int>(t.water.style), 0, 3);
                if(ImGui::Combo("Water style", &styleIdx,
                    "Stylized / Cartoon\0Realistic\0Cel-Shaded\0Custom Shader\0"))
                {
                    t.water.style = static_cast<TerrainWaterStyle>(styleIdx);
                    changed = true;
                }
                if(t.water.style == TerrainWaterStyle::Custom)
                {
                    ImGui::PushID("WaterCustomShader");
                    ImGui::TextUnformatted("Water shader (.hlsl)");
                    const std::string btnLabel = (t.water.customShader.empty()
                        ? std::string("Import / drop .hlsl shader...")
                        : t.water.customShader) + "###waterShaderBtn";
                    if(ImGui::Button(btnLabel.c_str(), ImVec2(-1.0f, 0.0f)))
                    {
                        importError.clear();
                        try
                        {
                            if(auto chosen = ChooseFile(L"HLSL pixel shaders (*.hlsl)\0*.hlsl\0"))
                            {
                                auto source = fs::weakly_canonical(*chosen);
                                auto root = fs::weakly_canonical(EditorProjectRoot());
                                auto relative = source.lexically_relative(root);
                                if(relative.empty() || relative.has_root_path() || *relative.begin() != L"Assets")
                                {
                                    auto dir = root / L"Assets" / L"Terrain" / L"Water";
                                    fs::create_directories(dir);
                                    auto target = dir / source.filename();
                                    for(int i = 1; fs::exists(target); ++i)
                                    {
                                        target = dir / (source.stem().wstring() + L"_" + std::to_wstring(i) + source.extension().wstring());
                                    }
                                    fs::copy_file(source, target);
                                    relative = target.lexically_relative(root);
                                }
                                t.water.customShader = EditorPathText(relative);
                                CrashOut::TerrainSystem::ReloadWaterShader(t);
                                changed = true;
                            }
                        }
                        catch(const std::exception& e)
                        {
                            importError = e.what();
                        }
                    }
                    if(auto dropped = AcceptAsset({ L".hlsl" }))
                    {
                        t.water.customShader = *dropped;
                        CrashOut::TerrainSystem::ReloadWaterShader(t);
                        changed = true;
                    }
                    if(ImGui::SmallButton("Reload Shader"))
                    {
                        CrashOut::TerrainSystem::ReloadWaterShader(t);
                    }
                    ImGui::SameLine();
                    if(ImGui::SmallButton("Create Template"))
                    {
                        importError.clear();
                        try
                        {
                            auto root = fs::weakly_canonical(EditorProjectRoot());
                            auto dir = root / L"Assets" / L"Terrain" / L"Water";
                            fs::create_directories(dir);
                            auto target = dir / L"CustomWater.hlsl";
                            for(int i = 1; fs::exists(target); ++i)
                            {
                                target = dir / (L"CustomWater_" + std::to_wstring(i) + L".hlsl");
                            }
                            std::ofstream out(target, std::ios::binary);
                            if(!out)
                            {
                                throw std::runtime_error("Could not write custom water shader template.");
                            }
                            out << R"(struct PixelInput
{
    float4 position : SV_POSITION;
    float2 tex : TEXTURE;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float3 localPosition : TEXCOORD2;
};

cbuffer WaterBuffer : register(b4)
{
    float4 cWaterTimeLevel; // x: time (sec), y: water level (local Y), z: style, w: opacity
    float4 cWaterWaves;     // x: wave height, y: wave speed, z: wave scale, w: foam width
    float4 cWaterBounds;    // x: terrain width, y: terrain depth, z: min height, w: max height
    float4 cWaterShallow;   // rgb: shallow color, w: hasHeightmap (0/1)
    float4 cWaterDeep;      // rgb: deep color, w: extendEnabled (0/1)
    float4 cWaterFoam;      // rgb: foam color, w: extendRange
    float4 cWaterEye;       // xyz: camera world position, w: 0
};

SamplerState gTextureSampler : register(s0);
Texture2D<float> gWaterHeightmap : register(t8);

float4 main(PixelInput input) : SV_Target
{
    float depth = 8.0;
    if (cWaterShallow.w > 0.5 && cWaterBounds.x > 0.001 && cWaterBounds.y > 0.001)
    {
        float2 uv = input.localPosition.xz / cWaterBounds.xy;
        if (uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0)
        {
            depth = max(0.0, cWaterTimeLevel.y - gWaterHeightmap.SampleLevel(gTextureSampler, uv, 0));
        }
    }
    float t = saturate(1.0 - exp(-depth * 0.25));
    float3 color = lerp(cWaterShallow.rgb, cWaterDeep.rgb, t);
    float foam = (cWaterShallow.w > 0.5) ? (1.0 - smoothstep(0.0, max(0.05, cWaterWaves.w), depth)) : 0.0;
    color = lerp(color, cWaterFoam.rgb, foam * 0.85);
    return float4(color, saturate(max(foam, cWaterTimeLevel.w)));
}
)";
                            out.close();
                            t.water.customShader = EditorPathText(target.lexically_relative(root));
                            CrashOut::TerrainSystem::ReloadWaterShader(t);
                            changed = true;
                        }
                        catch(const std::exception& e)
                        {
                            importError = e.what();
                        }
                    }
                    if(!t.water.customShader.empty())
                    {
                        ImGui::SameLine();
                        if(ImGui::SmallButton("Clear"))
                        {
                            t.water.customShader.clear();
                            CrashOut::TerrainSystem::ReloadWaterShader(t);
                            changed = true;
                        }
                    }
                    ImGui::TextDisabled("Entry: float4 main(PixelInput input) : SV_Target (b4 WaterBuffer, t8 Heightmap).");
                    ImGui::PopID();
                }

                ImGui::DragFloat("Wave height",&t.water.waveHeight,0.02f,0.0f,20.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::DragFloat("Wave speed",&t.water.waveSpeed,0.05f,0.0f,10.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::DragFloat("Wave scale",&t.water.waveScale,0.01f,0.01f,10.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::SliderFloat("Opacity",&t.water.opacity,0.0f,1.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::DragFloat("Foam width",&t.water.foamWidth,0.05f,0.0f,20.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                changed|=ImGui::ColorEdit3("Shallow color",t.water.shallowColor.data());
                changed|=ImGui::ColorEdit3("Deep color",t.water.deepColor.data());
                changed|=ImGui::ColorEdit3("Foam color",t.water.foamColor.data());
                ImGui::EndDisabled();

                ImGui::SeparatorText("Height Fog");
                changed|=ImGui::Checkbox("Enable height fog",&t.fog.enabled);
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Volumetric fog band placed between two heights relative to this terrain.");
                ImGui::BeginDisabled(!t.fog.enabled);
                ImGui::DragFloat("Min height",&t.fog.minHeight,0.25f,-512.0f,512.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::DragFloat("Max height",&t.fog.maxHeight,0.25f,-512.0f,512.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                if(t.fog.maxHeight < t.fog.minHeight) std::swap(t.fog.minHeight, t.fog.maxHeight);
                ImGui::DragFloat("Edge softness",&t.fog.edgeSoftness,0.2f,0.0f,256.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::DragFloat("Fog density",&t.fog.density,0.002f,0.0f,2.0f,"%.4f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::DragFloat("Start distance",&t.fog.startDistance,0.5f,0.0f,2000.0f,"%.1f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                ImGui::SliderFloat("Max opacity",&t.fog.maxOpacity,0.0f,1.0f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                changed|=ImGui::IsItemDeactivatedAfterEdit();
                changed|=ImGui::ColorEdit3("Fog color",t.fog.color.data());
                ImGui::EndDisabled();
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Terrain"))
            {
                static int selectedModifier = -1;
                static bool pendingEnableAuto = false;
                static bool pendingDisableAuto = false;
                static bool openTemplatesPopup = false;

                bool autoToggle = t.autoGenerate;
                if(ImGui::Checkbox("Auto generative", &autoToggle))
                {
                    if(autoToggle)
                    {
                        pendingEnableAuto = true;
                    }
                    else
                    {
                        pendingDisableAuto = true;
                    }
                }
                if(ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                {
                    ImGui::SetTooltip("Generate the terrain heightmap automatically from a stack of modifiers and templates.");
                }

                if(pendingEnableAuto)
                {
                    ImGui::OpenPopup("Enable auto-generative terrain?");
                    pendingEnableAuto = false;
                }
                if(pendingDisableAuto)
                {
                    ImGui::OpenPopup("Disable auto-generative terrain?");
                    pendingDisableAuto = false;
                }

                if(ImGui::BeginPopupModal("Enable auto-generative terrain?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
                {
                    ImGui::TextWrapped("Switching to Auto generative will replace the current sculpted heightmap with the procedural modifier stack.");
                    ImGui::TextWrapped("Manual height sculpting will be hidden until you bake or disable Auto generative.");
                    ImGui::Spacing();
                    if(ImGui::Button("Enable Auto generative"))
                    {
                        t.autoGenerate = true;
                        if(t.generator.modifiers.empty())
                        {
                            t.generator = BuildTerrainTemplate(TerrainTemplate::RollingHills, t.generator.seed);
                        }
                        selectedModifier = t.generator.modifiers.empty() ? -1 : 0;
                        t.GenerateTerrain();
                        paint.enabled = false;
                        changed = true;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("Cancel"))
                    {
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }

                if(ImGui::BeginPopupModal("Disable auto-generative terrain?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
                {
                    ImGui::TextWrapped("You are about to turn off Auto generative mode.");
                    ImGui::TextWrapped("Choose whether to keep the current generated terrain as a manual heightmap or clear its heights.");
                    ImGui::Spacing();
                    if(ImGui::Button("Keep current map"))
                    {
                        t.BakeGeneratedTerrain();
                        changed = true;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("Clear heights"))
                    {
                        t.autoGenerate = false;
                        if(t.SeparateTextureMap())
                        {
                            t.samples.clear();
                        }
                        else
                        {
                            for(auto& [key, sample] : t.samples)
                            {
                                sample.height = 0.0f;
                            }
                        }
                        t.Touch();
                        if(std::any_of(t.species.begin(), t.species.end(), [](const auto& s) { return s.autoPlace; }))
                        {
                            t.RebuildAutoFoliage();
                        }
                        changed = true;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("Cancel"))
                    {
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }

                if(t.autoGenerate)
                {
                    paint.enabled = false;
                    bool regenerate = false;

                    ImGui::SeparatorText("Generator");
                    if(ImGui::DragFloat("Base height", &t.generator.baseHeight, 0.25f, -256.0f, 256.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                    {
                        regenerate = true;
                    }
                    if(ImGui::IsItemDeactivatedAfterEdit())
                    {
                        changed = true;
                    }
                    if(ImGui::DragFloat("Height scale", &t.generator.heightScale, 0.02f, 0.0f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                    {
                        regenerate = true;
                    }
                    if(ImGui::IsItemDeactivatedAfterEdit())
                    {
                        changed = true;
                    }
                    int globalSeed = static_cast<int>(t.generator.seed);
                    if(ImGui::InputInt("Seed", &globalSeed))
                    {
                        t.generator.seed = static_cast<uint32_t>(globalSeed);
                        regenerate = true;
                        changed = true;
                    }
                    ImGui::SameLine();
                    if(ImGui::SmallButton("Random##GenSeed"))
                    {
                        static std::random_device device;
                        t.generator.seed = device();
                        regenerate = true;
                        changed = true;
                    }

                    ImGui::SeparatorText("Terrain Modifiers");
                    if(ImGui::Button("Templates"))
                    {
                        openTemplatesPopup = true;
                    }
                    ImGui::SameLine();
                    ImGui::BeginDisabled(t.generator.modifiers.size() >= static_cast<size_t>(TerrainMaxModifiers));
                    if(ImGui::Button("+ Add"))
                    {
                        TerrainModifier mod;
                        mod.name = "New Noise";
                        mod.type = TerrainModifierType::FbmNoise;
                        mod.blend = TerrainModifierBlend::Add;
                        mod.strength = 10.0f;
                        mod.frequency = 0.025f;
                        mod.seed = t.generator.seed + static_cast<uint32_t>(t.generator.modifiers.size() * 73u + 17u);
                        t.generator.modifiers.push_back(std::move(mod));
                        selectedModifier = static_cast<int>(t.generator.modifiers.size() - 1);
                        regenerate = true;
                        changed = true;
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if(ImGui::Button("Regenerate"))
                    {
                        regenerate = true;
                        changed = true;
                    }

                    if(openTemplatesPopup)
                    {
                        ImGui::OpenPopup("Terrain Templates");
                        openTemplatesPopup = false;
                    }
                    ImGui::SetNextWindowSize(ImVec2(430.0f, 0.0f), ImGuiCond_Appearing);
                    if(ImGui::BeginPopupModal("Terrain Templates", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
                    {
                        ImGui::TextDisabled("Pick a starting template to replace the current modifier stack.");
                        ImGui::Separator();
                        for(int tplIdx = 0; tplIdx < static_cast<int>(TerrainTemplate::Count); ++tplIdx)
                        {
                            const auto tpl = static_cast<TerrainTemplate>(tplIdx);
                            ImGui::PushID(tplIdx);
                            if(ImGui::Button(TerrainTemplateName(tpl), ImVec2(150.0f, 0.0f)))
                            {
                                t.ApplyTerrainTemplate(tpl);
                                selectedModifier = t.generator.modifiers.empty() ? -1 : 0;
                                changed = true;
                                ImGui::CloseCurrentPopup();
                            }
                            ImGui::SameLine();
                            ImGui::TextWrapped("%s", TerrainTemplateDescription(tpl));
                            ImGui::PopID();
                        }
                        ImGui::Separator();
                        if(ImGui::Button("Cancel"))
                        {
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::EndPopup();
                    }

                    if(selectedModifier >= static_cast<int>(t.generator.modifiers.size()))
                    {
                        selectedModifier = static_cast<int>(t.generator.modifiers.size()) - 1;
                    }
                    if(ImGui::BeginListBox("##terrain_modifiers", ImVec2(-1.0f, ImGui::GetTextLineHeightWithSpacing() * 5.2f)))
                    {
                        for(int modIdx = 0; modIdx < static_cast<int>(t.generator.modifiers.size()); ++modIdx)
                        {
                            const auto& mod = t.generator.modifiers[modIdx];
                            ImGui::PushID(modIdx);
                            const std::string displayName = mod.name.empty() ? TerrainModifierTypeName(mod.type) : mod.name;
                            const std::string rowLabel = (mod.enabled ? "[ON] " : "[OFF] ") + displayName +
                                "  (" + TerrainModifierBlendName(mod.blend) + ")###mod";
                            if(ImGui::Selectable(rowLabel.c_str(), selectedModifier == modIdx))
                            {
                                selectedModifier = modIdx;
                            }
                            ImGui::PopID();
                        }
                        if(t.generator.modifiers.empty())
                        {
                            ImGui::TextDisabled("No modifiers - click Templates or + Add.");
                        }
                        ImGui::EndListBox();
                    }
                    ImGui::TextDisabled("%zu / %d modifiers", t.generator.modifiers.size(), TerrainMaxModifiers);

                    if(selectedModifier >= 0 && selectedModifier < static_cast<int>(t.generator.modifiers.size()))
                    {
                        ImGui::BeginDisabled(selectedModifier <= 0);
                        if(ImGui::SmallButton("Up"))
                        {
                            std::swap(t.generator.modifiers[selectedModifier], t.generator.modifiers[selectedModifier - 1]);
                            --selectedModifier;
                            regenerate = true;
                            changed = true;
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        ImGui::BeginDisabled(selectedModifier + 1 >= static_cast<int>(t.generator.modifiers.size()));
                        if(ImGui::SmallButton("Down"))
                        {
                            std::swap(t.generator.modifiers[selectedModifier], t.generator.modifiers[selectedModifier + 1]);
                            ++selectedModifier;
                            regenerate = true;
                            changed = true;
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        ImGui::BeginDisabled(t.generator.modifiers.size() >= static_cast<size_t>(TerrainMaxModifiers));
                        if(ImGui::SmallButton("Duplicate"))
                        {
                            TerrainModifier copy = t.generator.modifiers[selectedModifier];
                            copy.name += " Copy";
                            copy.seed += 97u;
                            t.generator.modifiers.insert(t.generator.modifiers.begin() + selectedModifier + 1, std::move(copy));
                            ++selectedModifier;
                            regenerate = true;
                            changed = true;
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        if(ImGui::SmallButton("Remove"))
                        {
                            t.generator.modifiers.erase(t.generator.modifiers.begin() + selectedModifier);
                            if(selectedModifier >= static_cast<int>(t.generator.modifiers.size()))
                            {
                                selectedModifier = static_cast<int>(t.generator.modifiers.size()) - 1;
                            }
                            regenerate = true;
                            changed = true;
                        }

                        if(selectedModifier >= 0 && selectedModifier < static_cast<int>(t.generator.modifiers.size()))
                        {
                            auto& mod = t.generator.modifiers[selectedModifier];
                            ImGui::PushID(selectedModifier);
                            ImGui::SeparatorText("Selected Modifier");
                            if(ImGui::Checkbox("Enabled", &mod.enabled))
                            {
                                regenerate = true;
                                changed = true;
                            }
                            char nameBuf[128] = {};
                            mod.name.copy(nameBuf, sizeof(nameBuf) - 1);
                            if(ImGui::InputText("Name", nameBuf, sizeof(nameBuf)))
                            {
                                mod.name = nameBuf;
                            }
                            if(ImGui::IsItemDeactivatedAfterEdit())
                            {
                                changed = true;
                            }

                            const char* modTypes[] = {
                                TerrainModifierTypeName(TerrainModifierType::FbmNoise),
                                TerrainModifierTypeName(TerrainModifierType::RidgedMountains),
                                TerrainModifierTypeName(TerrainModifierType::BillowHills),
                                TerrainModifierTypeName(TerrainModifierType::Terrace),
                                TerrainModifierTypeName(TerrainModifierType::IslandFalloff),
                                TerrainModifierTypeName(TerrainModifierType::Valley),
                                TerrainModifierTypeName(TerrainModifierType::Plateau),
                                TerrainModifierTypeName(TerrainModifierType::Caldera),
                                TerrainModifierTypeName(TerrainModifierType::ConstantOffset),
                                TerrainModifierTypeName(TerrainModifierType::Smooth),
                                TerrainModifierTypeName(TerrainModifierType::FlattenLowlands)
                            };
                            int typeIdx = static_cast<int>(mod.type);
                            if(ImGui::Combo("Type", &typeIdx, modTypes, IM_ARRAYSIZE(modTypes)))
                            {
                                mod.type = static_cast<TerrainModifierType>(typeIdx);
                                regenerate = true;
                                changed = true;
                            }

                            const bool isFilter = mod.type == TerrainModifierType::Terrace ||
                                mod.type == TerrainModifierType::Plateau ||
                                mod.type == TerrainModifierType::Smooth ||
                                mod.type == TerrainModifierType::FlattenLowlands;
                            if(!isFilter)
                            {
                                const char* blendModes[] = { "Add", "Subtract", "Multiply", "Max", "Min", "Replace" };
                                int blendIdx = static_cast<int>(mod.blend);
                                if(ImGui::Combo("Blend", &blendIdx, blendModes, IM_ARRAYSIZE(blendModes)))
                                {
                                    mod.blend = static_cast<TerrainModifierBlend>(blendIdx);
                                    regenerate = true;
                                    changed = true;
                                }
                            }

                            const bool isNoise = mod.type == TerrainModifierType::FbmNoise ||
                                mod.type == TerrainModifierType::RidgedMountains ||
                                mod.type == TerrainModifierType::BillowHills;

                            if(mod.type == TerrainModifierType::Terrace)
                            {
                                if(ImGui::DragFloat("Height span", &mod.strength, 0.5f, 1.0f, 256.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::DragFloat("Steps", &mod.parameterA, 0.2f, 2.0f, 32.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Sharpness", &mod.parameterB, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Mix", &mod.gain, 0.05f, 0.95f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                            }
                            else if(mod.type == TerrainModifierType::Plateau || mod.type == TerrainModifierType::FlattenLowlands)
                            {
                                const char* heightLabel = (mod.type == TerrainModifierType::FlattenLowlands) ? "Plain height" : "Target height";
                                if(ImGui::DragFloat(heightLabel, &mod.parameterA, 0.5f, -256.0f, 256.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::DragFloat("Softness", &mod.parameterB, 0.2f, 0.1f, 64.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Mix", &mod.gain, 0.05f, 0.95f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                            }
                            else if(mod.type == TerrainModifierType::Smooth)
                            {
                                if(ImGui::SliderFloat("Radius", &mod.parameterA, 1.0f, 6.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Passes", &mod.parameterB, 1.0f, 8.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Mix", &mod.gain, 0.05f, 0.95f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                            }
                            else
                            {
                                if(ImGui::DragFloat("Strength", &mod.strength, 0.25f, -256.0f, 256.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                            }

                            if(isNoise)
                            {
                                if(ImGui::DragFloat("Frequency", &mod.frequency, 0.001f, 0.0005f, 0.5f, "%.4f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderInt("Octaves", &mod.octaves, 1, 8))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Lacunarity", &mod.lacunarity, 1.1f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Gain", &mod.gain, 0.05f, 0.95f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                int modSeed = static_cast<int>(mod.seed);
                                if(ImGui::InputInt("Modifier seed", &modSeed))
                                {
                                    mod.seed = static_cast<uint32_t>(modSeed);
                                    regenerate = true;
                                    changed = true;
                                }
                            }
                            else if(mod.type == TerrainModifierType::IslandFalloff)
                            {
                                if(ImGui::SliderFloat("Radius", &mod.parameterA, 0.1f, 1.8f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Edge curve", &mod.parameterB, 0.5f, 6.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                            }
                            else if(mod.type == TerrainModifierType::Valley)
                            {
                                if(ImGui::SliderFloat("Half width", &mod.parameterA, 0.05f, 1.2f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Angle (deg)", &mod.parameterB, 0.0f, 180.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                            }
                            else if(mod.type == TerrainModifierType::Caldera)
                            {
                                if(ImGui::SliderFloat("Rim radius", &mod.parameterA, 0.12f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                                if(ImGui::SliderFloat("Crater depth", &mod.parameterB, 0.0f, 1.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                {
                                    regenerate = true;
                                }
                                if(ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                            }
                            ImGui::PopID();
                        }
                    }

                    if(regenerate)
                    {
                        t.GenerateTerrain();
                    }

                    ImGui::Spacing();
                    ImGui::Separator();
                    ImGui::Spacing();
                    if(ImGui::Button("Set to non auto generative", ImVec2(-1.0f, 0.0f)))
                    {
                        t.BakeGeneratedTerrain();
                        changed = true;
                    }
                    if(ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                    {
                        ImGui::SetTooltip("Copy the current generated heightmap into this terrain and turn off Auto generative so you can sculpt by hand.");
                    }
                }
                else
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
                }

                // Auto-generating Roads / Paths layer (works on both generated & manual terrain).
                ImGui::Spacing();
                ImGui::SeparatorText("Roads / Paths");
                bool applyRoadsNow = false;
                if(ImGui::Checkbox("Auto-generate roads", &t.roads.enabled))
                {
                    changed = true;
                    if(t.roads.enabled)
                    {
                        applyRoadsNow = true;
                    }
                }
                if(t.roads.enabled)
                {
                    ImGui::SliderInt("Road count", &t.roads.count, 1, 8);
                    changed |= ImGui::IsItemDeactivatedAfterEdit();
                    ImGui::DragFloat("Road width", &t.roads.width, 0.1f, 0.5f, 32.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    changed |= ImGui::IsItemDeactivatedAfterEdit();
                    ImGui::DragFloat("Shoulder blend", &t.roads.blendWidth, 0.1f, 0.0f, 32.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    changed |= ImGui::IsItemDeactivatedAfterEdit();
                    ImGui::SliderFloat("Curviness", &t.roads.curviness, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    changed |= ImGui::IsItemDeactivatedAfterEdit();
                    ImGui::DragFloat("Road height offset", &t.roads.heightOffset, 0.02f, -8.0f, 8.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    changed |= ImGui::IsItemDeactivatedAfterEdit();

                    const std::string currentRoadTex = (t.textureListsEnabled && t.roads.paintLayer >= 0 &&
                        static_cast<size_t>(t.roads.paintLayer) < t.paintTextures.size())
                        ? TextureName(t.paintTextures[t.roads.paintLayer])
                        : "None (height only)";
                    if(ImGui::BeginCombo("Road texture", currentRoadTex.c_str()))
                    {
                        if(ImGui::Selectable("None (height only)", t.roads.paintLayer == -1))
                        {
                            t.roads.paintLayer = -1;
                            changed = true;
                        }
                        if(t.textureListsEnabled)
                        {
                            for(int texIdx = 0; texIdx < static_cast<int>(t.paintTextures.size()); ++texIdx)
                            {
                                ImGui::PushID(texIdx);
                                const std::string texLabel = TextureName(t.paintTextures[texIdx]);
                                if(ImGui::Selectable(texLabel.c_str(), t.roads.paintLayer == texIdx))
                                {
                                    t.roads.paintLayer = texIdx;
                                    changed = true;
                                }
                                ImGui::PopID();
                            }
                        }
                        ImGui::EndCombo();
                    }
                    if(!t.textureListsEnabled)
                    {
                        ImGui::TextDisabled("Enable texture layers in the Texture tab to paint roads.");
                    }

                    changed |= ImGui::Checkbox("Clear auto foliage on roads", &t.roads.clearFoliage);
                    if(t.roads.clearFoliage)
                    {
                        ImGui::Indent(14.0f);
                        changed |= ImGui::DragFloat("Min distance", &t.roads.foliageMinDistance, 0.1f, 0.0f, 64.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        if(ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                        {
                            ImGui::SetTooltip("Minimum distance from the flat road edge before auto-placed foliage starts again.");
                        }
                        changed |= ImGui::DragFloat("Edge noise", &t.roads.foliageEdgeNoise, 0.1f, 0.0f, 64.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        if(ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                        {
                            ImGui::SetTooltip("Random organic noise variation added to the clearance distance along the road.");
                        }
                        changed |= ImGui::DragFloat("Falloff distance", &t.roads.foliageFalloffDistance, 0.1f, 0.0f, 64.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        if(ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                        {
                            ImGui::SetTooltip("Distance over which auto-placed foliage smoothly fades back to full density.");
                        }
                        ImGui::Unindent(14.0f);
                    }
                    int roadSeed = static_cast<int>(t.roads.seed);
                    if(ImGui::InputInt("Road seed", &roadSeed))
                    {
                        t.roads.seed = static_cast<uint32_t>(roadSeed);
                        changed = true;
                    }
                    ImGui::SameLine();
                    if(ImGui::SmallButton("Random##RoadSeed"))
                    {
                        static std::random_device device;
                        t.roads.seed = device();
                        changed = true;
                    }

                    static int selectedRoadSystem = -1;
                    static int editingRoadSystem = -1;
                    static Entity editingRoadEntity = 0;
                    if(editingRoadEntity != entity || editingRoadSystem >= static_cast<int>(t.roadSystems.size()))
                    {
                        editingRoadSystem = -1;
                        editingRoadEntity = entity;
                    }
                    if(selectedRoadSystem >= static_cast<int>(t.roadSystems.size()))
                    {
                        selectedRoadSystem = static_cast<int>(t.roadSystems.size()) - 1;
                    }

                    const bool isEditingRoad = editingRoadSystem >= 0 && editingRoadSystem < static_cast<int>(t.roadSystems.size());
                    if(isEditingRoad)
                    {
                        const auto& editedSys = t.roadSystems[editingRoadSystem];
                        const std::string editName = editedSys.name.empty()
                            ? ("Road System " + std::to_string(editingRoadSystem + 1))
                            : editedSys.name;
                        ImGui::TextColored(EditorTheme::Colors::WARNING_AMBER, "Editing: %s", editName.c_str());
                        ImGui::SameLine();
                        if(ImGui::SmallButton("Cancel Edit"))
                        {
                            editingRoadSystem = -1;
                        }
                    }

                    const char* primaryRoadBtn = isEditingRoad ? "Update Road System" : "Generate Road System";
                    if(ImGui::Button(primaryRoadBtn, ImVec2(-1.0f, 0.0f)))
                    {
                        TerrainRoadSystem newSystem;
                        newSystem.name = isEditingRoad
                            ? t.roadSystems[editingRoadSystem].name
                            : ("Road System " + std::to_string(t.roadSystems.size() + 1));
                        newSystem.count = t.roads.count;
                        newSystem.width = t.roads.width;
                        newSystem.blendWidth = t.roads.blendWidth;
                        newSystem.curviness = t.roads.curviness;
                        newSystem.heightOffset = t.roads.heightOffset;
                        newSystem.paintLayer = t.roads.paintLayer;
                        newSystem.clearFoliage = t.roads.clearFoliage;
                        newSystem.foliageMinDistance = t.roads.foliageMinDistance;
                        newSystem.foliageEdgeNoise = t.roads.foliageEdgeNoise;
                        newSystem.foliageFalloffDistance = t.roads.foliageFalloffDistance;
                        newSystem.seed = t.roads.seed;
                        auto draft = std::make_shared<TerrainData>(static_cast<const TerrainData&>(t));
                        auto succeeded = std::make_shared<bool>(false);
                        auto* scenePtr = &scene;
                        auto* inspectorPtr = &inspector;
                        const int editIndex = isEditingRoad ? editingRoadSystem : -1;
                        EditorTheme::RunAsyncBusy(
                            isEditingRoad ? "Updating Road System..." : "Generating Road System...",
                            "Carving paths, painting roadbed, and updating foliage...",
                            [draft, newSystem, editIndex, succeeded]()
                            {
                                if(editIndex >= 0 && static_cast<size_t>(editIndex) < draft->roadSystems.size())
                                {
                                    draft->roadSystems[editIndex] = newSystem;
                                    draft->RebuildRoadSystems();
                                    *succeeded = true;
                                }
                                else
                                {
                                    *succeeded = draft->AddRoadSystem(newSystem) >= 0;
                                }
                            },
                            [scenePtr, inspectorPtr, entity, draft, succeeded]()
                            {
                                if(*succeeded)
                                {
                                    if(auto* terrain = scenePtr->GetRegistry().GetComponent<TerrainComponent>(entity))
                                    {
                                        static_cast<TerrainData&>(*terrain) = std::move(*draft);
                                        inspectorPtr->SaveInspector(*scenePtr, entity, true);
                                    }
                                }
                            });
                    }

                    if(!t.roadSystems.empty())
                    {
                        ImGui::Spacing();
                        ImGui::TextDisabled("Generated Road Systems (%zu) - right-click to edit or remove", t.roadSystems.size());
                        if(ImGui::BeginListBox("##road_systems", ImVec2(-1.0f, ImGui::GetTextLineHeightWithSpacing() * 3.8f)))
                        {
                            int removeIndex = -1;
                            for(int rsIdx = 0; rsIdx < static_cast<int>(t.roadSystems.size()); ++rsIdx)
                            {
                                const auto& sys = t.roadSystems[rsIdx];
                                ImGui::PushID(rsIdx);
                                const std::string sysName = sys.name.empty()
                                    ? ("Road System " + std::to_string(rsIdx + 1))
                                    : sys.name;
                                const bool isThisEditing = (editingRoadSystem == rsIdx);
                                const std::string label = (isThisEditing ? "* " : "") + sysName +
                                    " (" + std::to_string(sys.count) +
                                    " roads, w " + std::to_string(static_cast<int>(std::round(sys.width))) +
                                    ", seed " + std::to_string(sys.seed) + ")###rs";
                                if(ImGui::Selectable(label.c_str(), selectedRoadSystem == rsIdx))
                                {
                                    selectedRoadSystem = rsIdx;
                                }
                                if(ImGui::BeginPopupContextItem("RoadSystemActions"))
                                {
                                    if(ImGui::MenuItem("Edit"))
                                    {
                                        t.roads.count = sys.count;
                                        t.roads.width = sys.width;
                                        t.roads.blendWidth = sys.blendWidth;
                                        t.roads.curviness = sys.curviness;
                                        t.roads.heightOffset = sys.heightOffset;
                                        t.roads.paintLayer = sys.paintLayer;
                                        t.roads.clearFoliage = sys.clearFoliage;
                                        t.roads.foliageMinDistance = sys.foliageMinDistance;
                                        t.roads.foliageEdgeNoise = sys.foliageEdgeNoise;
                                        t.roads.foliageFalloffDistance = sys.foliageFalloffDistance;
                                        t.roads.seed = sys.seed;
                                        selectedRoadSystem = rsIdx;
                                        editingRoadSystem = rsIdx;
                                        editingRoadEntity = entity;
                                        changed = true;
                                    }
                                    if(ImGui::MenuItem("Remove"))
                                    {
                                        removeIndex = rsIdx;
                                    }
                                    ImGui::EndPopup();
                                }
                                ImGui::PopID();
                            }
                            ImGui::EndListBox();
                            if(removeIndex >= 0 && t.RemoveRoadSystem(removeIndex))
                            {
                                if(editingRoadSystem == removeIndex)
                                {
                                    editingRoadSystem = -1;
                                }
                                else if(removeIndex < editingRoadSystem)
                                {
                                    --editingRoadSystem;
                                }
                                selectedRoadSystem = (std::min)(selectedRoadSystem, static_cast<int>(t.roadSystems.size()) - 1);
                                changed = true;
                            }
                        }
                        if(ImGui::SmallButton("Clear All Roads"))
                        {
                            t.ClearRoadSystems();
                            selectedRoadSystem = -1;
                            editingRoadSystem = -1;
                            changed = true;
                        }
                    }
                }
                if(applyRoadsNow && !t.roadSystems.empty())
                {
                    if(t.autoGenerate)
                    {
                        t.GenerateTerrain();
                    }
                    else
                    {
                        t.RebuildRoadSystems();
                    }
                }

                // Quick button if any Terrain Object (house pad) exists in the scene.
                if(auto* objPool = scene.GetRegistry().GetPool<TerrainObjectComponent>(); objPool && !objPool->data.empty())
                {
                    ImGui::Spacing();
                    if(ImGui::Button("Update Terrain", ImVec2(-1.0f, 0.0f)))
                    {
                        auto footprints = TerrainSystem::BuildTerrainObjectFootprints(scene.GetRegistry(), static_cast<uint64_t>(entity));
                        if(!footprints.empty() || !t.objectBaseHeights.empty())
                        {
                            auto draft = std::make_shared<TerrainData>(static_cast<const TerrainData&>(t));
                            auto didChange = std::make_shared<bool>(false);
                            auto* scenePtr = &scene;
                            auto* inspectorPtr = &inspector;
                            EditorTheme::RunAsyncBusy(
                                "Updating Terrain...",
                                "Flattening object pads and refreshing foliage...",
                                [draft, footprints = std::move(footprints), didChange]()
                                {
                                    *didChange = draft->ApplyFootprints(footprints);
                                },
                                [scenePtr, inspectorPtr, entity, draft, didChange]()
                                {
                                    if(*didChange)
                                    {
                                        if(auto* terrain = scenePtr->GetRegistry().GetComponent<TerrainComponent>(entity))
                                        {
                                            static_cast<TerrainData&>(*terrain) = std::move(*draft);
                                            inspectorPtr->SaveInspector(*scenePtr, entity, true);
                                        }
                                    }
                                });
                        }
                    }
                }
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Texture"))
            {
                paint.brush.tool=TerrainTool::Texture;
                if(!t.textureListsEnabled)
                {
                    // Automatic conversion on every draw would immediately
                    // reapply an undone migration and destroy the redo branch.
                    paint.enabled=false;
                    ImGui::TextWrapped("Enable texture layers to edit legacy terrain paint.");
                    if(ImGui::Button("Enable texture layers")) {t.EnableTextureLists(); changed=true;}
                }
                if(t.textureListsEnabled)
                {
                if(ImGui::Button("Base texture settings",ImVec2(-1,0)))
                {
                    textures.baseDraft=t.baseTexture;
                    textures.ruleSelected=textures.baseDraft.rules.empty()?-1:0;
                    textures.error.clear(); paint.enabled=false;
                    ImGui::OpenPopup("Base texture settings");
                }
                ImGui::TextDisabled("%s",BaseModeName(t.baseTexture.mode));

                ImGui::SeparatorText("Paint textures");
                if(textures.selected>=int(t.paintTextures.size())) textures.selected=-1;
                bool openEdit=false,openRemove=false;
                if(ImGui::BeginListBox("##paint_textures",ImVec2(-1,ImGui::GetTextLineHeightWithSpacing()*4.5f)))
                {
                    for(int i=0;i<int(t.paintTextures.size());++i)
                    {
                        const auto& layer=t.paintTextures[i];
                        ImGui::PushID(i);
                        auto label=TextureName(layer)+"###paint";
                        if(ImGui::Selectable(label.c_str(),textures.selected==i&&!textures.erase))
                        {textures.selected=i; textures.erase=false;}
                        if(ImGui::BeginPopupContextItem("Texture actions"))
                        {
                            if(ImGui::MenuItem("Edit"))
                            {textures.OpenPaint(i,layer); openEdit=true;}
                            if(ImGui::MenuItem("Remove"))
                            {textures.removing=i; openRemove=true;}
                            ImGui::EndPopup();
                        }
                        ImGui::PopID();
                    }
                    if(t.paintTextures.empty()) ImGui::TextDisabled("No paint textures");
                    ImGui::EndListBox();
                }
                ImGui::BeginDisabled(t.paintTextures.size()>=TerrainMaxPaintTextures);
                if(ImGui::Button("+ Add texture"))
                {textures.OpenPaint(-1,TerrainTexture{}); openEdit=true;}
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::TextDisabled("%zu / %d",t.paintTextures.size(),TerrainMaxPaintTextures);
                ImGui::BeginDisabled(textures.selected<0);
                if(ImGui::SmallButton("Edit selected")&&textures.selected>=0)
                {textures.OpenPaint(textures.selected,t.paintTextures[textures.selected]); openEdit=true;}
                ImGui::SameLine();
                if(ImGui::SmallButton("Remove selected")&&textures.selected>=0)
                {textures.removing=textures.selected; openRemove=true;}
                ImGui::EndDisabled();

                if(openEdit){paint.enabled=false; ImGui::OpenPopup("Paint texture settings");}
                if(openRemove){paint.enabled=false; ImGui::OpenPopup("Remove paint texture");}
                ImGui::SetNextWindowSize(ImVec2(510,0),ImGuiCond_Appearing);
                if(ImGui::BeginPopupModal("Base texture settings",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
                {
                    BaseTextureControls(textures,t);
                    const bool incomplete=textures.baseDraft.mode!=TerrainBaseMode::Single &&
                        std::any_of(textures.baseDraft.rules.begin(),textures.baseDraft.rules.end(),
                            [](const auto& rule){return rule.texture.asset.empty();});
                    ImGui::BeginDisabled(incomplete);
                    if(ImGui::Button("Apply"))
                    {
                        auto settings=textures.baseDraft;
                        if(settings.mode==TerrainBaseMode::Single)
                            std::erase_if(settings.rules,[](const auto& rule){return rule.texture.asset.empty();});
                        if(t.SetBaseTexture(settings)){changed=true; ImGui::CloseCurrentPopup();}
                        else textures.error="Invalid base texture settings.";
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                    if(incomplete) ImGui::TextWrapped("Assign a texture to each material or remove the unfinished material.");
                    if(!textures.error.empty()) ImGui::TextWrapped("%s",textures.error.c_str());
                    if(!importError.empty()) ImGui::TextWrapped("%s",importError.c_str());
                    ImGui::EndPopup();
                }

                ImGui::SetNextWindowSize(ImVec2(480,0),ImGuiCond_Appearing);
                if(ImGui::BeginPopupModal("Paint texture settings",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
                {
                    ImGui::InputText("Name",textures.name,sizeof(textures.name));
                    TextureControls(textures.paintDraft,t);
                    ImGui::BeginDisabled(textures.paintDraft.asset.empty());
                    if(ImGui::Button(textures.editing<0?"Create":"Apply"))
                    {
                        textures.paintDraft.name=textures.name;
                        int index=textures.editing;
                        bool ok=index<0?(index=t.AddPaintTexture(textures.paintDraft))>=0:
                            t.EditPaintTexture(index,textures.paintDraft);
                        if(ok)
                        {
                            changed=true; textures.selected=index; textures.erase=false;
                            ImGui::CloseCurrentPopup();
                        }
                        else textures.error="Invalid texture or the paint texture limit was reached.";
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                    if(!textures.error.empty()) ImGui::TextWrapped("%s",textures.error.c_str());
                    if(!importError.empty()) ImGui::TextWrapped("%s",importError.c_str());
                    ImGui::EndPopup();
                }
                if(ImGui::BeginPopupModal("Remove paint texture",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
                {
                    int i=textures.removing;
                    if(i>=0&&i<int(t.paintTextures.size()))
                        ImGui::TextWrapped("Remove %s and its painted coverage? Automatic base texture will show through.",
                            TextureName(t.paintTextures[i]).c_str());
                    if(ImGui::Button("Remove texture and paint"))
                    {
                        if(t.RemovePaintTexture(i))
                        {
                            changed=true;
                            if(textures.selected==i) textures.selected=-1;
                            else if(textures.selected>i) --textures.selected;
                        }
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }

                ImGui::Checkbox("Erase painted textures",&textures.erase);
                paint.brush.layer=textures.erase?-1:textures.selected;
                ImGui::SeparatorText("Paint brush");
                bool canPaint=textures.erase||textures.selected>=0;
                if(!canPaint){paint.enabled=false; ImGui::TextDisabled("Select a texture to paint.");}
                ImGui::BeginDisabled(!canPaint);
                brushControls();
                ImGui::EndDisabled();
                }
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Foliage"))
            {
                if(std::any_of(t.plantAssets.begin(),t.plantAssets.end(),[](const auto& a){return !a.empty();}))
                {
                    if(ImGui::Button("Convert legacy foliage entries"))
                    {t.MigrateLegacySpecies(); t.TouchFoliage(); changed=true;}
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
                            auto label=SpeciesName(type)+(type.autoPlace?" [Auto]":"")+" ("+std::to_string(count)+")###entry";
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
                const bool hasAnyAuto=std::any_of(t.species.begin(),t.species.end(),[](const auto& s){return s.autoPlace;});
                const bool selectedAuto=!erase && foliage.selected>=0 && size_t(foliage.selected)<t.species.size() &&
                    t.species[foliage.selected].autoPlace;
                if(hasAnyAuto)
                {
                    if(ImGui::Button("Rebuild Auto-Placed"))
                    {
                        auto draft = std::make_shared<TerrainData>(static_cast<const TerrainData&>(t));
                        auto* scenePtr = &scene;
                        auto* inspectorPtr = &inspector;
                        EditorTheme::RunAsyncBusy(
                            "Generating Foliage...",
                            "Rebuilding auto-placed foliage across the terrain...",
                            [draft]()
                            {
                                draft->RebuildAutoFoliage();
                            },
                            [scenePtr, inspectorPtr, entity, draft]()
                            {
                                if(auto* terrain = scenePtr->GetRegistry().GetComponent<TerrainComponent>(entity))
                                {
                                    static_cast<TerrainData&>(*terrain) = std::move(*draft);
                                    inspectorPtr->SaveInspector(*scenePtr, entity, true);
                                }
                            });
                    }
                }
                ImGui::SeparatorText("Paint brush");
                bool canPaint=erase || (foliage.selected>=0 && !selectedAuto);
                if(selectedAuto)
                {
                    paint.enabled=false;
                    ImGui::TextDisabled("Auto place is enabled for this foliage.");
                    ImGui::TextDisabled("Edit its settings or turn off Auto place to paint by hand.");
                    if(ImGui::SmallButton("Edit Auto-Place Settings"))
                    {
                        foliage.Open(foliage.selected,t.species[foliage.selected]);
                        ImGui::OpenPopup("Foliage settings");
                    }
                }
                else if(!canPaint){paint.enabled=false; ImGui::TextDisabled("Select a foliage entry to paint.");}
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
    if(changed) inspector.SaveInspector(scene,entity,true);
}
