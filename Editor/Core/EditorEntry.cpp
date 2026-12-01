#pragma once
#include "Editor.h"
#include "EditorApp.h"
#include "Core/ComApartment.h"

int main()
{
    CrashOut::ComApartment com;
	EditorApp editorApp;
	editorApp.Init();
	while (editorApp.GetEditorWindow().UpdateOpenWindow())
	{
		if (editorApp.GetEditorWindow().IsMinimized())
			continue;
		editorApp.Update();
	}
	editorApp.Shutdown();
}