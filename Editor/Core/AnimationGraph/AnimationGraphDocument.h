#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace GraphEditor
{
    struct Point { float x=0, y=0; };
    struct Clip
    {
        std::string file;
        int index=0;
        float threshold=0;
        float thresholdY=0;
    };
    struct State
    {
        std::string name;
        Point position;
        bool loop=true;
        float speed=1;
        bool blend=false;
        std::string blendParameter;
        std::vector<Clip> clips{{}};
        bool blend2D=false;
        std::string blendParameterY;
    };
    struct Parameter
    {
        std::string name;
        float value=0;
        bool boolean=false; // UI type only; runtime parameters are floats (0/1 for bool).
    };
    struct Condition
    {
        std::string parameter;
        std::string op=">";
        float value=0;
    };
    struct Transition
    {
        std::string from, to;
        float duration=.15f;
        float exitTime=-1;
        std::vector<Condition> conditions;
    };

    // Editor-only document. Runtime v1 fields stay unchanged; layout/type metadata
    // is in "editor", which the runtime loader ignores.
    class Document
    {
    public:
        std::string initial;
        std::vector<State> states;
        std::vector<Parameter> parameters;
        std::vector<Transition> transitions;
        Point anyPosition{30,30};

        static Document Parse(const std::string& json);
        std::string Serialize() const;
        void Validate() const;
        int FindState(const std::string& name) const;
        int FindParameter(const std::string& name) const;
        int AddState(Point position, int blendDimensions=0);
        void SetBlendDimensions(size_t index,int dimensions);
        int AddParameter(bool boolean=false);
        void RenameState(size_t index, const std::string& name);
        void RenameParameter(size_t index, const std::string& name);
        void DeleteState(size_t index);
        void DeleteParameter(size_t index);
        int AddTransition(const std::string& from,const std::string& to);
    };
}
