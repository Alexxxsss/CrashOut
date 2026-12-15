#include "AssetBrowser.h"
#include "AssetThumbnails.h"
#include "TestSupport.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <filesystem>
#include <fstream>
#include <chrono>
#include <iostream>
#include <cstring>
#include <string>

int main()
{
    namespace fs = std::filesystem;
    struct Fixture
    {
        fs::path root = fs::temp_directory_path() / ("CrashOutBrowserTest-" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())) / "Sandbox";
        ~Fixture() { std::error_code ec; fs::remove_all(root.parent_path(), ec); }
    } fixture;
    fs::create_directories(fixture.root / "Assets/Models");
    fs::create_directories(fixture.root.parent_path() / "GameScripts/Scripts/Player");
    std::ofstream(fixture.root.parent_path() / "GameScripts/Scripts/Player/Movement.cpp") << "";
    CHECK(GetAssetVisual("folder",true)==AssetVisual::Folder);
    CHECK(GetAssetVisual("A.CPP",false)==AssetVisual::Script);
    CHECK(GetAssetVisual("A.animgraph",false)==AssetVisual::Animation);
    CHECK(GetAssetVisual("A.UI",false)==AssetVisual::UI);
    CHECK(GetAssetVisual("Menu.OTF",false)==AssetVisual::Font);
    CHECK(GetAssetVisual("A.wav",false)==AssetVisual::Audio);
    CHECK(GetAssetVisual("A.png",false)==AssetVisual::Texture);
    CHECK(GetAssetVisual("A.material",false)==AssetVisual::Material);
    CHECK(GetAssetVisual("A.fbx",false)==AssetVisual::Model);
    CHECK(GetAssetVisual("Assets/Skyboxes/A.dds",false)==AssetVisual::Skybox);
    fs::create_directories(fixture.root / "Assets/Prefabs");
    fs::create_directories(fixture.root / "Assets/Textures");
    fs::create_directories(fixture.root / "Scenes");
    std::ofstream(fixture.root / "Assets/Models/Cube.obj") << "";
    std::ofstream(fixture.root / "Assets/Models/Loose.PREFAB") << "{}";
    fs::create_directories(fixture.root / "Scenes/Nested");
    std::ofstream(fixture.root / "Scenes/Nested/Other.json") << "{}";
    std::ofstream(fixture.root / "Scenes/notes.txt") << "";
    std::ofstream(fixture.root / "Assets/Prefabs/CoolThingie.prefab") << "{}";
    std::ofstream(fixture.root / "Scenes/CrashScene.json") << "{}";
    std::ofstream(fixture.root / "Scenes/EmberCitadel.json") << "{}";
    try
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(900, 600);
        io.DeltaTime = 1.0f / 60;
        unsigned char* pixels; int width, height;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        ImGui::LoadIniSettingsFromMemory(
            "[Window][Assets]\nPos=20,20\nSize=370,400\nCollapsed=0\n\n"
            "[Window][Prefabs & Scenes]\nPos=420,20\nSize=440,400\nCollapsed=0\n\n");
        AssetBrowser browser(fixture.root);
        std::string rendered;
        auto frame = [&](float dt = 1.0f/60, bool editable = true) {
            io.DeltaTime = dt;
            ImGui::NewFrame();
            ImGui::LogToBuffer();
            auto result = browser.Draw(fixture.root / "Scenes/CrashScene.json", editable, false);
            rendered = GImGui->LogBuffer.c_str();
            ImGui::LogFinish();
            ImGui::Render();
            return result;
        };
        frame(); frame();
        auto child = [&](const char* name) -> ImGuiWindow* {
            for (auto* w : GImGui->Windows)
                if (w->Active && std::strstr(w->Name, name)) return w;
            return nullptr;
        };
        auto row = [&](const char* name, int n) {
            auto* w = child(name); CHECK(w);
            return ImVec2(w->DC.CursorStartPos.x + 45,
                w->DC.CursorStartPos.y + ImGui::GetFontSize()/2 + n*(ImGui::GetFontSize()+ImGui::GetStyle().ItemSpacing.y));
        };
        auto doubleClick = [&](ImVec2 pos, bool editable = true) {
            io.AddMousePosEvent(pos.x,pos.y); frame(0.5f,editable);
            io.AddMouseButtonEvent(0,true); auto first=frame(1.0f/60,editable); CHECK(!first);
            io.AddMouseButtonEvent(0,false); frame(1.0f/60,editable);
            io.AddMouseButtonEvent(0,true); auto second=frame(1.0f/60,editable);
            io.AddMouseButtonEvent(0,false); frame(1.0f/60,editable);
            return second;
        };
        auto contains = [&](const char* text) { return rendered.find(text) != std::string::npos; };
        CHECK(ImGui::FindWindowByName("Assets"));
        auto* documents = ImGui::FindWindowByName("Prefabs & Scenes"); CHECK(documents);
        CHECK(child("AssetFiles") && child("PrefabFiles"));
        CHECK(child("AssetFiles")->RootWindow != child("PrefabFiles")->RootWindow);
        CHECK(contains("[Folder] Models"));
        CHECK(contains("[Folder] Textures"));
        CHECK(!contains("[Folder] Prefabs"));
        CHECK(contains("[Prefab] CoolThingie.prefab"));
        CHECK(contains("[Prefab] Models/Loose.PREFAB"));
        CHECK(!contains("[Scene]"));
        // A single click selects a tile, and a double click opens a folder.
        auto tile = [&](int n) {
            auto* w=child("AssetFiles"); CHECK(w);
            const float size=ImGui::GetFontSize()*6.f;
            return ImVec2(w->DC.CursorStartPos.x+n*(size+ImGui::GetStyle().ItemSpacing.x)+size*.5f,
                w->DC.CursorStartPos.y+size*.5f);
        };
        auto click = [&](ImVec2 pos) {
            io.AddMousePosEvent(pos.x,pos.y); frame(.5f);
            io.AddMouseButtonEvent(0,true); frame();
            io.AddMouseButtonEvent(0,false); return frame();
        };
        auto rootCrumb = [&]() {
            auto* w=ImGui::FindWindowByName("Assets"); CHECK(w);
            return ImVec2(w->DC.CursorStartPos.x+15,w->DC.CursorStartPos.y+6);
        };
        CHECK(contains("[Folder] Scripts"));
        auto inspect=click(tile(0));
        CHECK(inspect && inspect->action==AssetBrowser::Action::Inspect);
        CHECK(browser.SelectedAsset().filename()=="Models");
        auto folder=doubleClick(tile(0));
        CHECK(folder && folder->path.filename()=="Models");
        CHECK(browser.SelectedAsset().empty());
        CHECK(contains("[Model] Cube.obj"));
        CHECK(!contains("[File] Loose.PREFAB"));
        CHECK(!contains("[Prefab] Loose.PREFAB"));
        CHECK(contains("[Prefab] Models/Loose.PREFAB"));
        click(rootCrumb()); frame();
        CHECK(contains("[Folder] Models"));
        auto scripts=doubleClick(tile(1));
        CHECK(scripts && scripts->path.filename()=="Scripts");
        CHECK(contains("[Folder] Player"));
        auto player=doubleClick(tile(0));
        CHECK(player && player->path.filename()=="Player");
        CHECK(contains("[Script] Movement.cpp"));
        // The intermediate breadcrumb returns one level, not to the root.
        const auto* assetWindow=ImGui::FindWindowByName("Assets");
        const auto& style=ImGui::GetStyle();
        const float scriptsX=assetWindow->DC.CursorStartPos.x+
            ImGui::CalcTextSize("Assets").x+2*style.FramePadding.x+
            ImGui::CalcTextSize(">").x+2*style.ItemSpacing.x+
            ImGui::CalcTextSize("Scripts").x*.5f+style.FramePadding.x;
        click(ImVec2(scriptsX,rootCrumb().y)); frame();
        CHECK(contains("[Folder] Player"));
        CHECK(!contains("[Script] Movement.cpp"));
        doubleClick(tile(0));
        CHECK(contains("[Script] Movement.cpp"));
        click(rootCrumb()); frame();
        CHECK(contains("[Folder] Models"));
        doubleClick(tile(0));
        CHECK(contains("[Model] Cube.obj"));
        auto loose = doubleClick(row("PrefabFiles", 0));
        CHECK(loose && loose->action == AssetBrowser::Action::Open);
        CHECK(loose->path == fixture.root / "Assets/Models/Loose.PREFAB");
        auto prefab = doubleClick(row("PrefabFiles", 1));
        CHECK(prefab && prefab->action == AssetBrowser::Action::Open);
        CHECK(prefab->path.filename() == "CoolThingie.prefab");
        frame(1.0f/60, false);
        CHECK(!doubleClick(row("PrefabFiles", 1), false));
        frame();
        // Click the actual Scenes tab in the separate documents window.
        auto* tabs = GImGui->TabBars.GetByKey(documents->GetID("DocumentCategories"));
        CHECK(tabs && tabs->Tabs.Size == 2);
        const auto& sceneTab = tabs->Tabs[1];
        float x = tabs->BarRect.Min.x + sceneTab.Offset + sceneTab.Width/2;
        float y = tabs->BarRect.GetCenter().y;
        io.AddMousePosEvent(x,y); frame(0.5f);
        io.AddMouseButtonEvent(0,true); CHECK(!frame());
        io.AddMouseButtonEvent(0,false); CHECK(!frame());
        frame();
        CHECK(child("SceneFiles"));
        CHECK(contains("[Scene] CrashScene.json (open)"));
        CHECK(contains("[Scene] Nested/Other.json"));
        CHECK(!contains("notes.txt"));
        CHECK(!contains("[Prefab]"));
        CHECK(contains("[Model] Cube.obj"));
        auto scene = doubleClick(row("SceneFiles", 1));
        CHECK(scene && scene->action == AssetBrowser::Action::Open);
        CHECK(scene->path.filename() == "EmberCitadel.json");
        frame(1.0f/60, false);
        CHECK(!doubleClick(row("SceneFiles", 1), false));
        frame();
        auto nested = doubleClick(row("SceneFiles", 2));
        CHECK(nested && nested->path == fixture.root / "Scenes/Nested/Other.json");
        ImGui::DestroyContext();
        std::cout << "PASS: asset grid, type icons, scripts, breadcrumbs, document tabs and edit lockout\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
