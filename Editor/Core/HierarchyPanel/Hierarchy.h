#pragma once
#include <EditorVector.h>
#include <vector>
#include <CrashOut/Scene/SceneSerializer.h>
#include <CrashOut/Scene/Scene.h>


class Inspector;

class Hierarchy
{
public:
	Hierarchy();
	~Hierarchy() = default;


	void Init();
	void Update(CrashOut::Scene& scene, Entity& selectedEntity, Inspector& inspector);
	bool SaveHierarchy(CrashOut::Scene& scene);

private:
	CrashOut::SceneSerializer ss;
	void DrawEntityNode(CrashOut::Scene& scene, Entity entity, Entity& selectedEntity, Inspector& inspector);

	Entity myPendingChild = 0;
	Entity myPendingParent = 0;
};