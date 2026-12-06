#pragma once
#include "Editor.h"
#include "EditorApp.h"
#include "Core/ComApartment.h"
#include <chrono>

int main()
{
    CrashOut::ComApartment com;
	EditorApp editorApp;
	editorApp.Init();
	while (true)
	{
        const auto frameStart = std::chrono::steady_clock::now();
        if (!editorApp.GetEditorWindow().UpdateOpenWindow()) break;
		if (editorApp.GetEditorWindow().IsMinimized())
			continue;
		editorApp.Update(frameStart);
	}
	editorApp.Shutdown();
}