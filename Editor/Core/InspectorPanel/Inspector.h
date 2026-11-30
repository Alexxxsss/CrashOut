#pragma once
#include <EditorVector.h>
#include "Component.h"
#include <vector>
#include <CrashOut/Scene/SceneSerializer.h>
#include <CrashOut/Scene/Scene.h>
#include <Resources/ResourceManager.h>
#include "Scripting/ScriptRegistry.h"
#include <string>

class EditorDocument;

class Inspector
{
public:
	Inspector(ResourceManager& resources, EditorDocument& document);

	ResourceManager& GetResources()
	{
		return myResources;
	}
	~Inspector() = default;


	void Init();
	void Update(CrashOut::Scene& scene, Entity& selectedEntity, const CrashOut::ScriptRegistry& scriptRegistry);
	void LoadInspectorComponents(CrashOut::Scene& scene, Entity& selectedEntity);
	bool SaveInspector(CrashOut::Scene& scene);
	bool ConsumeBuildRequest()
	{
		bool requested = myBuildRequested;

		myBuildRequested = false;

		return requested;
	}
private:
	void DrawPrefab(
		CrashOut::Scene& scene,
		Entity entity);

	std::string myPrefabStatus;


	void DrawAddComponent(CrashOut::Scene& scene, Entity entity, const CrashOut::ScriptRegistry& scriptRegistry);

	void DrawScripts(CrashOut::Scene& scene, Entity entity, const CrashOut::ScriptRegistry& scriptRegistry);


	bool myBuildRequested = false;
	ResourceManager& myResources;
	EditorDocument& myDocument;
	std::vector<Component> allComponents;
	
};