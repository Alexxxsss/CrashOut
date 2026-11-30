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
	void Update(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector);
	bool SaveHierarchy(CrashOut::Scene& scene);

private:
	EditorDocument& myDocument;
    ResourceManager& myResources;
    std::string myClipboard;
    Entity myRenameEntity = 0;
    Entity myLastSelection = 0;
    bool myRevealSelection = false;
    char myRenameBuffer[256]{};
	void DrawEntityNode(CrashOut::Scene& scene, Entity entity, Entity& selectedEntity, Inspector& inspector);

	Entity myPendingChild = 0;
	Entity myPendingParent = 0;
};