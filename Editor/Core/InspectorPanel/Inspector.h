#pragma once
#include <EditorVector.h>
#include "Component.h"
#include <vector>
#include <CrashOut/Scene/SceneSerializer.h>
#include <CrashOut/Scene/Scene.h>
#include <Resources/ResourceManager.h>
class Inspector
{
public:
	explicit Inspector(ResourceManager& resources);

	ResourceManager& GetResources()
	{
		return myResources;
	}
	~Inspector() = default;


	void Init();
	void Update(CrashOut::Scene& scene, Entity& selectedEntity);
	void LoadInspectorComponents(CrashOut::Scene& scene, Entity& selectedEntity);
	bool SaveInspector(CrashOut::Scene& scene);

private:
	ResourceManager& myResources;
	std::vector<Component> allComponents;
	
};