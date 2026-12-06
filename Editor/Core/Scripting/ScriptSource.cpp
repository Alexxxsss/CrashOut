#include "ScriptSource.h"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <optional>
#include <regex>
#include <stdexcept>

namespace fs = std::filesystem;

fs::path ScriptSource::Directory(const fs::path& projectRoot)
{
    // GameScripts is a sibling of Sandbox, not a runtime asset directory.
    return projectRoot.parent_path() / "GameScripts" / "Scripts";
}

bool ScriptSource::IsSourceFile(const fs::path& path)
{
    auto ext = path.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(),
        [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return ext == L".h" || ext == L".hpp" || ext == L".hh" || ext == L".hxx" ||
        ext == L".cpp" || ext == L".cc" || ext == L".cxx" || ext == L".c" ||
        ext == L".inl" || ext == L".ipp";
}

fs::path ScriptSource::FindRegistered(const std::string& type, const fs::path& directory)
{
    if (!fs::is_directory(directory))
        throw std::runtime_error("GameScripts/Scripts directory was not found.");

    // Resolve files with the existing ScriptGenerator/CMake registration convention.
    const auto name = fs::u8path(type);
    if (!name.empty() && !name.has_root_path() && !name.has_parent_path() &&
        name != L"." && name != L"..")
    {
        for (const auto* extension : {L".h", L".hpp", L".cpp"})
        {
            auto candidate = directory / name;
            candidate += extension;
            if (fs::is_regular_file(candidate) && !fs::is_symlink(candidate))
                return candidate;
        }
    }

    // Custom scripts do not necessarily use the same registered name and filename.
    // Resolve a literal registry.Register<...>("Name", ...) declaration on demand.
    static const std::regex registration(R"REG(\bRegister\s*<[^;{}]*?>\s*\(\s*"([^"\\]*)")REG");
    std::optional<fs::path> match;
    for (const auto& entry : fs::recursive_directory_iterator(directory))
    {
        if (entry.is_symlink() || !entry.is_regular_file() || !IsSourceFile(entry.path()))
            continue;
        std::ifstream file(entry.path(), std::ios::binary);
        if (!file) continue;
        std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        for (std::sregex_iterator it(source.begin(), source.end(), registration), end; it != end; ++it)
        {
            if ((*it)[1].str() != type) continue;
            if (match && *match != entry.path())
                throw std::runtime_error("More than one source file registers script: " + type);
            match = entry.path();
            break;
        }
    }
    if (match) return *match;
    throw std::runtime_error("Cannot find source for script: " + type);
}

void ScriptSource::Open(const fs::path& path)
{
    const auto absolute = fs::absolute(path).make_preferred();
    if (!IsSourceFile(absolute) || !fs::is_regular_file(absolute))
        throw std::runtime_error("Script source file is missing or unsupported.");
    const auto file = absolute.wstring();
    const auto directory = absolute.parent_path().wstring();
    auto result = ShellExecuteW(nullptr, L"open", file.c_str(), nullptr,
        directory.c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32)
    {
        const auto arguments = L"\"" + file + L"\"";
        result = ShellExecuteW(nullptr, L"open", L"notepad.exe", arguments.c_str(),
            directory.c_str(), SW_SHOWNORMAL);
    }
    if (reinterpret_cast<INT_PTR>(result) <= 32)
        throw std::runtime_error("Could not open script in a text editor.");
}
