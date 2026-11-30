#pragma once
#include <EditorVector.h>
#include <vector>
#include <CrashOut/Scene/SceneSerializer.h>
#include <CrashOut/Scene/Scene.h>


class Inspector;
class EditorDocument;

class Hierarchy
{
public:
	explicit Hierarchy(EditorDocument& document);
	~Hierarchy() = default;


	void Init();
	void Update(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector);
	bool SaveHierarchy(CrashOut::Scene& scene);

private:
	EditorDocument& myDocument;
	void DrawEntityNode(CrashOut::Scene& scene, Entity entity, Entity& selectedEntity, Inspector& inspector);

	Entity myPendingChild = 0;
	Entity myPendingParent = 0;
};