#pragma once
#include <EditorVector.h>
#include "Component.h"
#include <vector>
#include <CrashOut/Scene/SceneSerializer.h>
#include <CrashOut/Scene/Scene.h>
#include <Resources/ResourceManager.h>
#include "Scripting/ScriptRegistry.h"
#include <string>
#include "Renderer/MaterialAsset.h"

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


    void DrawAsset(const std::filesystem::path& path, bool disabled);
    void Init();
	void Update(CrashOut::Scene& scene, Entity& selectedEntity, const CrashOut::ScriptRegistry& scriptRegistry, bool canEdit = true);
	void LoadInspectorComponents(CrashOut::Scene& scene, Entity& selectedEntity);
	bool SaveInspector(CrashOut::Scene& scene, Entity entity, bool terrain=false);
    void FinishPendingEdit(CrashOut::Scene& scene);
    void RequestAddComponent(Entity entity) { myAddComponentEntity = entity; }
	bool ConsumeBuildRequest()
	{
		bool requested = myBuildRequested;

		myBuildRequested = false;

		return requested;
	}
private:
    const CrashOut::Scene* myEditScene=nullptr;
    Entity myEditEntity=0;
    std::filesystem::path myInspectedAsset;
    MaterialAsset myMaterialDraft;
    std::string myAssetStatus;
    std::string myScriptSourceStatus;
    std::vector<char> myShaderText;
    bool myAssetLoaded=false;
    Entity myAddComponentEntity = 0;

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