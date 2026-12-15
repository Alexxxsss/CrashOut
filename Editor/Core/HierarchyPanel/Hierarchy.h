#pragma once
#include <EditorVector.h>
#include <vector>
#include <CrashOut/Scene/SceneSerializer.h>
#include <CrashOut/Scene/Scene.h>

class Inspector;
class ResourceManager;
class EditorDocument;

class Hierarchy
{
public:
    explicit Hierarchy(EditorDocument& document, ResourceManager& resources);
    ~Hierarchy() = default;
    void Init();
    void Update(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector, bool canEdit = true);
    bool SaveHierarchy(CrashOut::Scene& scene, Entity entity=0);

    enum class ClipboardAction { Copy, Paste, Duplicate };
    bool CanClipboardAction(ClipboardAction action, const CrashOut::Scene& scene, Entity selection) const;
    bool PerformClipboardAction(ClipboardAction action, CrashOut::Scene& scene,
        Entity& selection, Inspector& inspector);
    bool IsFocused() const { return myFocused; }

private:
    enum class Action { None, CreateRoot, CreateChild, AddComponent, Rename, Delete,
        Unparent, Copy, Paste, Duplicate };
    void Queue(Action action, Entity entity = 0) { myAction = action; myActionEntity = entity; }
    void ExecuteAction(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector, bool canEdit);
    void DrawDialogs(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector, bool canEdit);
    void DrawEntityNode(CrashOut::Scene& scene, Entity entity, Entity& selectedEntity, Inspector& inspector, bool canEdit);
    void AcceptReparentDrop(Entity parent);

    EditorDocument& myDocument;
    ResourceManager& myResources;
    std::string myClipboard;
    Action myAction = Action::None;
    Entity myActionEntity = 0;
    Entity myCreateParent = 0;
    Entity myRenameEntity = 0;
    Entity myDeleteEntity = 0;
    Entity myLastSelection = 0;
    bool myRevealSelection = false;
    bool myFocused = false;
    char myRenameBuffer[256]{};
    char myCreateBuffer[128] = "New Entity";
    Entity myPendingChild = 0;
    Entity myPendingParent = 0;
};
