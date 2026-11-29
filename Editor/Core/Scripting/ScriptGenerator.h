#pragma once

#include <string>
#include <filesystem>

class ScriptGenerator
{
public:

    static std::filesystem::path Create(
        const std::string& name
    );
};