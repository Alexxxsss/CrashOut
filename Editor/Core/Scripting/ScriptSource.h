#pragma once

#include <filesystem>
#include <string>

// Shared source-file navigation for the Assets browser and the Inspector.
namespace ScriptSource
{
    std::filesystem::path Directory(const std::filesystem::path& projectRoot);
    bool IsSourceFile(const std::filesystem::path& path);

    // Generated scripts use the registered type name as the header's filename.
    // Manually registered aliases are also resolved when their name is a literal.
    std::filesystem::path FindRegistered(const std::string& type,
        const std::filesystem::path& scriptsDirectory);

    // Open in the Windows-associated editor, or Notepad if no association exists.
    void Open(const std::filesystem::path& path);
}
