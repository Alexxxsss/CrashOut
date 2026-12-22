#include "GameBuildPanel.h"
#include "EditorDocument.h"
#include "EditorTheme.h"
#include "Core/AssetPack.h"
#include "Core/ProjectSettings.h"
#include "Renderer/MaterialAsset.h"
#include "imgui.h"
#include <d3dcompiler.h>
#include <cwctype>
#include <sstream>
#include <unordered_set>

#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <system_error>
#include <fstream>
#include <optional>
#include <stdexcept>

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

namespace
{
    const fs::path ProjectRoot = CRASHOUT_SOURCE_DIR;
    const fs::path SceneFolder = ProjectRoot / "Sandbox" / "Scenes";
    const fs::path AssetsFolder = ProjectRoot / "Sandbox" / "Assets";
    const fs::path ShadersFolder = ProjectRoot / "CrashOut" / "Shaders";

    std::string Utf8(const fs::path& path)
    {
        auto bytes = path.generic_u8string();
        return {bytes.begin(), bytes.end()};
    }

    void CheckHR(HRESULT hr)
    {
        if (FAILED(hr))
            throw std::runtime_error("Windows file dialog failed.");
    }

    std::optional<fs::path> PickPath(HWND owner, bool pickFolder)
    {
        // S_OK and S_FALSE both require CoUninitialize.
        CheckHR(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED |
            COINIT_DISABLE_OLE1DDE));
        struct ComScope { ~ComScope() { CoUninitialize(); } } comScope;

        ComPtr<IFileOpenDialog> dialog;
        CheckHR(CoCreateInstance(CLSID_FileOpenDialog, nullptr,
            CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf())));
        DWORD options = 0;
        CheckHR(dialog->GetOptions(&options));
        options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
        options |= pickFolder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST;
        CheckHR(dialog->SetOptions(options));
        if (pickFolder)
        {
            CheckHR(dialog->SetTitle(L"Choose an empty export folder"));
        }
        else
        {
            const COMDLG_FILTERSPEC filters[] = {{L"Windows icon (*.ico)", L"*.ico"}};
            CheckHR(dialog->SetFileTypes(1, filters));
            CheckHR(dialog->SetFileTypeIndex(1));
            CheckHR(dialog->SetTitle(L"Choose a game icon"));
        }

        HRESULT result = dialog->Show(owner);
        if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED))
            return std::nullopt;
        CheckHR(result);

        ComPtr<IShellItem> item;
        CheckHR(dialog->GetResult(item.GetAddressOf()));
        PWSTR rawPath = nullptr;
        CheckHR(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath));
        struct PathScope
        {
            PWSTR value;
            ~PathScope() { CoTaskMemFree(value); }
        } pathScope{rawPath};
        return fs::path(rawPath);
    }

    // ImGui InputText stores UTF-8. Reject names Windows cannot use as files.
    fs::path GameExecutableName(const char* name)
    {
        const auto text = fs::u8path(name).wstring();
        if (text.empty() || text.size() > 240 || text.front() == L' ' ||
            text.back() == L' ' || text.back() == L'.' ||
            text.find_first_of(L"<>:\"/\\|?*") != std::wstring::npos ||
            std::any_of(text.begin(), text.end(), [](wchar_t c) { return c < 32; }))
            throw std::runtime_error("Enter a valid Windows game name, without an extension.");

        auto base = text.substr(0, text.find(L'.'));
        while (!base.empty() && base.back() == L' ') base.pop_back();
        for (auto& c : base)
            if (c >= L'a' && c <= L'z') c -= L'a' - L'A';
        const bool numberedDevice = base.size() == 4 &&
            (base.compare(0, 3, L"COM") == 0 || base.compare(0, 3, L"LPT") == 0) &&
            std::wstring(L"123456789\u00b9\u00b2\u00b3").find(base[3]) != std::wstring::npos;
        if (base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL" ||
            base == L"CONIN$" || base == L"CONOUT$" || numberedDevice)
            throw std::runtime_error("This game name is reserved by Windows.");
        if (text.size() >= 4 && CompareStringOrdinal(text.c_str() + text.size() - 4,
            4, L".exe", 4, TRUE) == CSTR_EQUAL)
            throw std::runtime_error("Enter the game name without .exe.");
        return fs::path(text + L".exe");
    }

    // A Windows .ico contains a directory followed by one or more images.
    // EXE resources store each image separately, plus an icon group directory.
    struct IconFile
    {
        std::vector<unsigned char> bytes;
        std::vector<unsigned char> group;
        struct Image { DWORD offset; DWORD size; };
        std::vector<Image> images;
    };

    IconFile ReadIcon(const fs::path& path)
    {
        if (!fs::is_regular_file(path) ||
            CompareStringOrdinal(path.extension().c_str(), -1, L".ico", -1, TRUE) != CSTR_EQUAL)
            throw std::runtime_error("Choose a Windows .ico file.");

        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input) throw std::runtime_error("Cannot open icon file.");
        const std::streamoff length = input.tellg();
        if (length < std::streamoff(6) || length > std::streamoff(32 * 1024 * 1024))
            throw std::runtime_error("Invalid icon file size (maximum 32 MB).");

        IconFile icon;
        icon.bytes.resize(static_cast<size_t>(length));
        input.seekg(0);
        if (!input.read(reinterpret_cast<char*>(icon.bytes.data()),
            static_cast<std::streamsize>(icon.bytes.size())))
            throw std::runtime_error("Cannot read icon file.");

        const auto& b = icon.bytes;
        auto u16 = [&b](size_t i) -> unsigned {
            return unsigned(b[i]) | (unsigned(b[i + 1]) << 8);
        };
        auto u32 = [&b](size_t i) -> DWORD {
            return DWORD(b[i]) | (DWORD(b[i + 1]) << 8) |
                (DWORD(b[i + 2]) << 16) | (DWORD(b[i + 3]) << 24);
        };
        const unsigned count = u16(4);
        const size_t directoryEnd = 6 + size_t(count) * 16;
        if (u16(0) != 0 || u16(2) != 1 || count == 0 || directoryEnd > b.size())
            throw std::runtime_error("Invalid .ico directory.");

        icon.group.assign(b.begin(), b.begin() + 6);
        for (unsigned i = 0; i < count; ++i)
        {
            const size_t entry = 6 + size_t(i) * 16;
            const DWORD size = u32(entry + 8);
            const DWORD offset = u32(entry + 12);
            if (!size || offset < directoryEnd || offset > b.size() || size > b.size() - offset)
                throw std::runtime_error("Invalid image data in .ico file.");

            // Validate that Windows can decode the image before exporting it.
            // The decoder requires a DWORD-aligned buffer; .ico offsets need not be aligned.
            std::vector<DWORD> aligned((size_t(size) + 3) / 4);
            std::copy_n(b.data() + offset, size, reinterpret_cast<unsigned char*>(aligned.data()));
            HICON decoded = CreateIconFromResourceEx(reinterpret_cast<PBYTE>(aligned.data()),
                size, TRUE, 0x00030000, 0, 0, 0);
            if (!decoded) throw std::runtime_error("Windows cannot decode an image in this .ico file.");
            DestroyIcon(decoded);

            icon.images.push_back({offset, size});
            // Copy the first 12 bytes; replace the file offset with a resource ID.
            icon.group.insert(icon.group.end(), b.begin() + entry, b.begin() + entry + 12);
            const unsigned id = i + 1;
            icon.group.push_back(static_cast<unsigned char>(id & 0xff));
            icon.group.push_back(static_cast<unsigned char>(id >> 8));
        }
        return icon;
    }

    void EmbedIcon(const fs::path& executable, IconFile& icon)
    {
        // Edit only the exported copy, never the CMake build output.
        HANDLE update = BeginUpdateResourceW(executable.c_str(), FALSE);
        if (!update)
            throw std::system_error(GetLastError(), std::system_category(), "Cannot open executable resources");
        struct ResourceScope
        {
            HANDLE handle;
            ~ResourceScope() { if (handle) EndUpdateResourceW(handle, TRUE); }
        } scope{update};

        constexpr WORD language = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);
        for (size_t i = 0; i < icon.images.size(); ++i)
        {
            const auto& image = icon.images[i];
            // Resource type 3 is RT_ICON; each image has its own numeric ID.
            if (!UpdateResourceW(update, MAKEINTRESOURCEW(3),
                MAKEINTRESOURCEW(static_cast<WORD>(i + 1)), language,
                icon.bytes.data() + image.offset, image.size))
                throw std::system_error(GetLastError(), std::system_category(), "Cannot write icon image");
        }
        // Resource type 14 is RT_GROUP_ICON; ID 1 is loaded by the runtime.
        if (!UpdateResourceW(update, MAKEINTRESOURCEW(14), MAKEINTRESOURCEW(1),
            language, icon.group.data(), static_cast<DWORD>(icon.group.size())))
            throw std::system_error(GetLastError(), std::system_category(), "Cannot write icon group");

        scope.handle = nullptr; // EndUpdateResource closes the handle.
        if (!EndUpdateResourceW(update, FALSE))
            throw std::system_error(GetLastError(), std::system_category(), "Cannot save executable icon");
    }

    // Switches the exported executable PE subsystem between CUI (console window)
    // and GUI (no console window at all), keeping the existing CRT entry point intact.
    void SetExecutableConsole(const fs::path& executable, bool showConsole)
    {
        std::fstream file(executable, std::ios::in | std::ios::out | std::ios::binary);
        if (!file)
        {
            throw std::runtime_error("Cannot open exported executable to configure console subsystem.");
        }
        IMAGE_DOS_HEADER dos{};
        file.read(reinterpret_cast<char*>(&dos), sizeof(dos));
        if (!file || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0)
        {
            throw std::runtime_error("Invalid PE DOS header on exported executable.");
        }
        file.seekg(dos.e_lfanew, std::ios::beg);
        DWORD signature = 0;
        IMAGE_FILE_HEADER coff{};
        file.read(reinterpret_cast<char*>(&signature), sizeof(signature));
        file.read(reinterpret_cast<char*>(&coff), sizeof(coff));
        if (!file || signature != IMAGE_NT_SIGNATURE || coff.SizeOfOptionalHeader < sizeof(WORD))
        {
            throw std::runtime_error("Invalid PE NT header on exported executable.");
        }
        const std::streamoff optStart = static_cast<std::streamoff>(dos.e_lfanew) + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);
        file.seekg(optStart, std::ios::beg);
        WORD magic = 0;
        file.read(reinterpret_cast<char*>(&magic), sizeof(magic));
        if (!file || (magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC && magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC))
        {
            throw std::runtime_error("Unsupported PE optional header format on exported executable.");
        }
        const std::streamoff subsystemOffset = optStart + (magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC
            ? static_cast<std::streamoff>(offsetof(IMAGE_OPTIONAL_HEADER64, Subsystem))
            : static_cast<std::streamoff>(offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem)));
        const std::streamoff checksumOffset = optStart + (magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC
            ? static_cast<std::streamoff>(offsetof(IMAGE_OPTIONAL_HEADER64, CheckSum))
            : static_cast<std::streamoff>(offsetof(IMAGE_OPTIONAL_HEADER32, CheckSum)));
        const WORD targetSubsystem = showConsole ? IMAGE_SUBSYSTEM_WINDOWS_CUI : IMAGE_SUBSYSTEM_WINDOWS_GUI;
        const DWORD zeroChecksum = 0;
        file.seekp(subsystemOffset, std::ios::beg);
        file.write(reinterpret_cast<const char*>(&targetSubsystem), sizeof(targetSubsystem));
        file.seekp(checksumOffset, std::ios::beg);
        file.write(reinterpret_cast<const char*>(&zeroChecksum), sizeof(zeroChecksum));
        file.flush();
        if (!file)
        {
            throw std::runtime_error("Failed to update PE subsystem on exported executable.");
        }
    }

    // Use filesystem identity so Windows case differences and junctions
    // cannot accidentally put the export inside its input directories.
    bool Inside(const fs::path& folder, const fs::path& root)
    {
        if (!fs::exists(root)) return false;
        for (auto current = fs::canonical(folder);; current = current.parent_path())
        {
            if (fs::equivalent(current, root)) return true;
            if (current == current.parent_path()) return false;
        }
    }

    void ValidateOutput(const fs::path& folder)
    {
        if (folder.empty() || !fs::is_directory(folder) || !fs::is_empty(folder))
            throw std::runtime_error("Choose an existing, empty export folder.");
        for (const auto& source : {AssetsFolder, SceneFolder, ShadersFolder,
                                   ProjectRoot / "bin", fs::path(CRASHOUT_BUILD_DIR)})
        {
            if (Inside(folder, source))
                throw std::runtime_error("Export outside the assets, scenes, shaders and build output directories.");
        }
    }
}

void GameBuildPanel::RefreshScenes(const fs::path& scenePath)
{
    myScenes.clear();
    for (const auto& entry : fs::directory_iterator(SceneFolder))
    {
        if (entry.is_regular_file() && entry.path().extension() == ".json")
            myScenes.push_back(entry.path().filename());
    }
    std::sort(myScenes.begin(), myScenes.end());
    if (std::find(myScenes.begin(), myScenes.end(), myStartScene) == myScenes.end())
    {
        myStartScene = scenePath.filename();
        if (std::find(myScenes.begin(), myScenes.end(), myStartScene) == myScenes.end())
            myStartScene = myScenes.empty() ? fs::path{} : myScenes.front();
    }
}

void GameBuildPanel::Draw(HWND owner, const CrashOut::Scene& scene, EditorDocument& document, bool unavailable)
{
    const auto& scenePath = document.path;
    if (!myOpen) return;
    if (myRefreshOnOpen)
    {
        ImGui::SetNextWindowFocus();
        ImGui::SetNextWindowCollapsed(false);
        myRefreshOnOpen = false;
        if (!IsBuilding())
        {
            try { RefreshScenes(scenePath); }
            catch (const std::exception& e) { myStatus = e.what(); }
        }
    }
    ImGui::SetNextWindowSize(ImVec2(480, 0), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Build Project", &myOpen, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::BeginDisabled(IsBuilding() || unavailable);
        ImGui::TextUnformatted("Game Name");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##GameName", myGameName.data(), myGameName.size());

        ImGui::Spacing();
        ImGui::TextUnformatted("Game Icon (.ico)");
        ImGui::TextWrapped("%s", myIconPath.empty() ? "Default Windows icon" : Utf8(myIconPath).c_str());
        if (ImGui::Button("Browse Icon..."))
        {
            try
            {
                if (auto icon = PickPath(owner, false))
                {
                    ReadIcon(*icon);
                    myIconPath = *icon;
                    myStatus.clear();
                }
            }
            catch (const std::exception& e) { myStatus = e.what(); }
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear Icon"))
        {
            myIconPath.clear();
            myStatus.clear();
        }

        ImGui::Spacing();
        ImGui::TextUnformatted("Start Scene");
        const auto preview = myStartScene.empty() ? std::string("No scenes found") : Utf8(myStartScene);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##StartScene", preview.c_str()))
        {
            for (const auto& path : myScenes)
            {
                bool selected = path == myStartScene;
                if (ImGui::Selectable(Utf8(path).c_str(), selected)) myStartScene = path;
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::Spacing();
        ImGui::TextUnformatted("Export Folder");
        ImGui::TextWrapped("%s", myOutputFolder.empty() ? "No folder selected" : Utf8(myOutputFolder).c_str());
        if (ImGui::Button("Browse..."))
        {
            try
            {
                if (auto folder = PickPath(owner, true))
                {
                    ValidateOutput(*folder);
                    myOutputFolder = *folder;
                    myStatus.clear();
                }
            }
            catch (const std::exception& e) { myStatus = e.what(); }
        }
        ImGui::Spacing();
        ImGui::Checkbox("Pack & compress assets (game.pak)", &myPackAssets);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("Compiles shaders to bytecode, compresses (XPRESS_HUFF), obfuscates,\nand packs Assets, Scenes, and Shaders into a single game.pak file.");
        }
        ImGui::Checkbox("Console in build", &myShowConsole);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        {
            ImGui::SetTooltip("On: opens a console window when running the game executable.\nOff: launches cleanly with no console window.");
        }
        ImGui::TextWrapped("Build uses saved scenes. Use an empty folder.");
        if (document.IsDirty()) ImGui::TextColored(ImVec4(1.f,.3f,.3f,1.f), "Save the current scene with Ctrl+S before building.");
        ImGui::BeginDisabled(document.IsDirty() || myStartScene.empty() || myOutputFolder.empty() || myGameName[0] == '\0');
        if (ImGui::Button("Build & Export"))
        {
            try
            {
                ValidateOutput(myOutputFolder);
                GameExecutableName(myGameName.data());
                if (!myIconPath.empty()) ReadIcon(myIconPath);
                if (!fs::is_regular_file(SceneFolder / myStartScene))
                    throw std::runtime_error("Start scene no longer exists.");
                // Verify the live document too, in case an in-progress edit has
                // not yet reached its usual inspector/viewport commit boundary.
                if (!document.RecordEdit(scene) || document.IsDirty())
                    throw std::runtime_error("Save the current scene with Ctrl+S before building.");
                myBuilder.StartBuild();
                myStatus = "Compiling game...";
            }
            catch (const std::exception& e) { myStatus = e.what(); }
        }
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Close")) myOpen = false;
        if (!myStatus.empty()) ImGui::TextWrapped("%s", myStatus.c_str());
    }
    ImGui::End();
}

void GameBuildPanel::Update()
{
    auto result = myBuilder.Update();
    if (!result.has_value()) return;
    if (!*result)
    {
        myStatus = "Compilation failed. See GameBuild.log in the CMake build directory.";
        return;
    }
    try
    {
        ExportFiles();
    }
    catch (const std::exception& e)
    {
        myStatus = std::string("Export failed: ") + e.what() +
            " (The folder may contain partial output; choose a fresh empty folder.)";
    }
}

void GameBuildPanel::ExportFiles()
{
    ValidateOutput(myOutputFolder);
    const auto executable = myOutputFolder / GameExecutableName(myGameName.data());
    std::optional<IconFile> icon;
    if (!myIconPath.empty()) icon = ReadIcon(myIconPath);
    const auto manifest = fs::path(CRASHOUT_BUILD_DIR) /
        (std::wstring(L"GameExportFiles-") + CRASHOUT_BUILD_CONFIG + L".txt");
    std::ifstream files(manifest);
    if (!files) throw std::runtime_error("Missing export manifest. Reconfigure CMake.");
    std::string line;
    while (std::getline(files, line))
    {
        if (line.empty()) continue;
        const auto source = fs::u8path(line);
        const auto fname = source.filename().wstring();
        const auto destination = fname == L"GameRuntime.exe"
            ? executable
            : (fname == L"GameScriptsd.dll" ? myOutputFolder / L"GameScripts.dll" : myOutputFolder / fname);
        fs::copy_file(source, destination, fs::copy_options::overwrite_existing);
    }
    if (files.bad()) throw std::runtime_error("Cannot read export manifest.");
    if (!fs::is_regular_file(executable)) throw std::runtime_error("GameRuntime.exe missing from export manifest.");
    if (icon) EmbedIcon(executable, *icon);
    SetExecutableConsole(executable, myShowConsole);

    if (myPackAssets)
    {
        const fs::path packPath = myOutputFolder / "game.pak";
        const std::string startSceneLine = Utf8(myStartScene) + "\n";
        auto statusPtr = &myStatus;
        auto execPath = executable;
        auto stats = std::make_shared<CrashOut::AssetPack::PackWriter::Stats>();
        auto errorMsg = std::make_shared<std::string>();

        EditorTheme::RunAsyncBusy(
            "Packing Game Assets...",
            "Compiling shaders, compressing, and building game.pak...",
            [packPath, startSceneLine, stats, errorMsg]()
            {
                try
                {
                    CrashOut::AssetPack::PackWriter writer;
                    std::unordered_set<std::string> customVS;
                    std::unordered_set<std::string> customPS;

                    auto addFolder = [&](const fs::path& aRoot, const std::string& aPrefix, bool aSkipRawHlsl)
                    {
                        if (!fs::is_directory(aRoot))
                        {
                            return;
                        }
                        for (const auto& entry : fs::recursive_directory_iterator(aRoot))
                        {
                            if (!entry.is_regular_file())
                            {
                                continue;
                            }
                            const auto& filePath = entry.path();
                            auto ext = filePath.extension().wstring();
                            std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                            if (aSkipRawHlsl && (ext == L".hlsl" || ext == L".hlsli"))
                            {
                                if (ext == L".hlsl")
                                {
                                    const auto rel = Utf8(filePath.lexically_relative(aRoot));
                                    if (rel.rfind("Terrain/Water/", 0) == 0)
                                    {
                                        customPS.insert(aPrefix + "/" + rel);
                                    }
                                }
                                continue;
                            }
                            const auto rel = Utf8(filePath.lexically_relative(aRoot));
                            const std::string logical = aPrefix + "/" + rel;
                            writer.AddFile(logical, filePath);

                            if (ext == L".material")
                            {
                                try
                                {
                                    const auto mat = MaterialAsset::Load(filePath);
                                    if (!mat.vertexShader.empty()) customVS.insert(mat.vertexShader);
                                    if (!mat.pixelShader.empty()) customPS.insert(mat.pixelShader);
                                }
                                catch (...) {}
                            }
                        }
                    };

                    addFolder(AssetsFolder, "Assets", true);
                    addFolder(SceneFolder, "Scenes", false);

                    // Compile all engine shaders into binary DXBC bytecode inside game.pak.
                    const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
                    auto addShader = [&](const char* aFile, const char* anEntry, const char* aTarget)
                    {
                        const std::string rel = std::string("Shaders/") + aFile;
                        writer.AddCompiledShader(ShadersFolder / aFile, rel, anEntry, aTarget, flags);
                    };

                    addShader("Vertex.hlsl", "main", "vs_5_0");
                    addShader("Pixel.hlsl", "main", "ps_5_0");
                    addShader("TerrainVS.hlsl", "main", "vs_5_0");
                    addShader("Terrain.hlsl", "main", "ps_5_0");
                    addShader("TerrainFoliage.hlsl", "main", "ps_5_0");
                    addShader("TerrainFoliageInstancedVS.hlsl", "main", "vs_5_0");
                    addShader("TerrainFoliageInstancedPS.hlsl", "main", "ps_5_0");
                    addShader("WaterVS.hlsl", "main", "vs_5_0");
                    addShader("Water.hlsl", "main", "ps_5_0");
                    addShader("ShadowDepth.hlsl", "main", "vs_5_0");
                    addShader("ShadowCutout.hlsl", "main", "ps_5_0");
                    addShader("Skinning.hlsl", "main", "cs_5_0");
                    addShader("Particles.hlsl", "VSMain", "vs_5_0");
                    addShader("Particles.hlsl", "PSMain", "ps_5_0");
                    addShader("Skybox.hlsl", "VSMain", "vs_5_0");
                    addShader("Skybox.hlsl", "PSCube", "ps_5_0");
                    addShader("Skybox.hlsl", "PSPanorama", "ps_5_0");
                    addShader("PostProcess.hlsl", "FullscreenVS", "vs_5_0");
                    addShader("PostProcess.hlsl", "ExtractBloom", "ps_5_0");
                    addShader("PostProcess.hlsl", "BlurBloom", "ps_5_0");
                    addShader("PostProcess.hlsl", "LogLuminance", "ps_5_0");
                    addShader("PostProcess.hlsl", "AdaptExposure", "ps_5_0");
                    addShader("PostProcess.hlsl", "Volumetric", "ps_5_0");
                    addShader("PostProcess.hlsl", "BlurVolume", "ps_5_0");
                    addShader("PostProcess.hlsl", "Composite", "ps_5_0");
                    addShader("PostProcess.hlsl", "Finish", "ps_5_0");

                    for (const auto& vsPath : customVS)
                    {
                        writer.AddCompiledShader(ProjectRoot / "Sandbox" / fs::u8path(vsPath), vsPath, "main", "vs_5_0", flags);
                    }
                    for (const auto& psPath : customPS)
                    {
                        writer.AddCompiledShader(ProjectRoot / "Sandbox" / fs::u8path(psPath), psPath, "main", "ps_5_0", flags);
                    }

                    const auto settingsPath = ProjectRoot / "Sandbox" / "ProjectSettings.json";
                    if (fs::is_regular_file(settingsPath))
                    {
                        writer.AddFile("ProjectSettings.json", settingsPath);
                    }
                    else
                    {
                        const std::string defaults = "{\"version\":1}\n";
                        writer.AddBytes("ProjectSettings.json", defaults.data(), defaults.size());
                    }
                    writer.AddBytes("StartScene.txt", startSceneLine.data(), startSceneLine.size());

                    *stats = writer.Write(packPath);
                }
                catch (const std::exception& e)
                {
                    *errorMsg = e.what();
                }
            },
            [statusPtr, execPath, stats, errorMsg]()
            {
                if (!errorMsg->empty())
                {
                    *statusPtr = "Pack failed: " + *errorMsg;
                    return;
                }
                const double rawMB = static_cast<double>(stats->rawBytes) / (1024.0 * 1024.0);
                const double packMB = static_cast<double>(stats->packBytes) / (1024.0 * 1024.0);
                const int pct = stats->rawBytes > 0
                    ? static_cast<int>(100.0 * (1.0 - static_cast<double>(stats->packBytes) / static_cast<double>(stats->rawBytes)))
                    : 0;
                std::ostringstream oss;
                oss.precision(2);
                oss << std::fixed
                    << "Export complete: " << Utf8(execPath)
                    << " | game.pak: " << stats->entryCount << " entries, "
                    << packMB << " MB (from " << rawMB << " MB, " << pct << "% saved)";
                *statusPtr = oss.str();
            });
        return;
    }

    for (const auto& source : {AssetsFolder, SceneFolder, ShadersFolder})
        fs::copy(source, myOutputFolder / source.filename(), fs::copy_options::recursive);

    CrashOut::ProjectSettings::Load(ProjectRoot / "Sandbox" / "ProjectSettings.json")
        .Save(myOutputFolder / "ProjectSettings.json");
    std::ofstream config(myOutputFolder / "StartScene.txt", std::ios::binary);
    config << Utf8(myStartScene) << '\n';
    config.close();
    if (!config) throw std::runtime_error("Cannot write StartScene.txt.");
    myStatus = "Export complete: " + Utf8(executable);
}
