#include "ScriptGenerator.h"

#include <fstream>
#include <regex>
#include <stdexcept>

std::filesystem::path ScriptGenerator::Create(
    const std::string& name)
{
    const std::regex validName(
        "[A-Za-z][A-Za-z0-9_]*"
    );

    if (!std::regex_match(name, validName))
    {
        throw std::runtime_error(
            "Invalid script name"
        );
    }

    auto directory =
        std::filesystem::path(CRASHOUT_SOURCE_DIR)
        / "GameScripts"
        / "Scripts";

    std::filesystem::create_directories(directory);

    auto path = directory / (name + ".h");

    if (std::filesystem::exists(path))
    {
        throw std::runtime_error(
            "Script already exists"
        );
    }

    std::ofstream file(path);

    if (!file)
        throw std::runtime_error("Cannot create script");

    const std::string className = "Script_" + name;

    file
        << "#pragma once\n\n"
        << "#include \"Scripting/ScriptRegistry.h\"\n\n"

        << "class " << className
        << " : public CrashOut::Script\n"
        << "{\n"
        << "public:\n\n"

        << "    void OnStart() override\n"
        << "    {\n"
        << "    }\n\n"

        << "    void OnUpdate(float deltaTime) override\n"
        << "    {\n"
        << "    }\n\n"

        << "    void OnFixedUpdate(float dt) override\n"
        << "    {\n"
        << "    }\n\n"

        << "    void OnDestroy() override\n"
        << "    {\n"
        << "    }\n"

        << "};\n\n"

        << "inline void Register_" << name << "(\n"
        << "    CrashOut::ScriptRegistry& registry)\n"
        << "{\n"

        << "    registry.Register<" << className
        << ">(\"" << name << "\");\n"

        << "}\n";

    file.close();

    if (!file)
        throw std::runtime_error("Cannot write script");

    return path;
}
std::filesystem::path ScriptGenerator::CreateUIObject(const std::string& name)
{
    if(!std::regex_match(name,std::regex("[A-Za-z][A-Za-z0-9_]*")))
        throw std::runtime_error("Use a C++ identifier for the UI object type");
    auto directory=std::filesystem::path(CRASHOUT_SOURCE_DIR)/"GameScripts"/"Scripts";
    std::filesystem::create_directories(directory);
    auto path=directory/(name+".h");
    if(std::filesystem::exists(path))throw std::runtime_error("A script with that name already exists");
    std::ofstream file(path);
    if(!file)throw std::runtime_error("Cannot create UI object script");
    file << "#pragma once\n#include \"Scripting/ScriptRegistry.h\"\n\n"
        << "class UI_" << name << " : public CrashOut::UIObject\n{\npublic:\n"
        << "    void OnStart(CrashOut::UIElement& e,const CrashOut::UIObjectContext& context) override {}\n"
        << "    void OnUpdate(CrashOut::UIElement& e,const CrashOut::UIObjectContext& context,float dt) override {}\n"
        << "    void OnClick(CrashOut::UIElement& e,const CrashOut::UIObjectContext& context) override {}\n"
        << "    // Editor-only drawing: use e.customDraw, without gameplay logic.\n"
        << "    void OnPreview(CrashOut::UIElement& e) override {}\n"
        << "};\n\ninline void Register_" << name << "(CrashOut::ScriptRegistry& registry)\n{\n"
        << "    registry.RegisterUIObject<UI_" << name << ">(\"" << name << "\");\n}\n";
    file.close();
    if(!file)throw std::runtime_error("Cannot write UI object script");
    return path;
}
