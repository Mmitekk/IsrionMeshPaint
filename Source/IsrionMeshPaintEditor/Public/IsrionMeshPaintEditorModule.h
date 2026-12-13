// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class FIsrionMeshPaintEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void RegisterToolbarExtensions();
	void UnregisterToolbarExtensions();
	void ExtendStaticMeshEditorToolbar();
	void RegisterContentBrowserExtensions();

	FDelegateHandle ToolMenusStartupHandle;
	FDelegateHandle SkelMeshToolbarExtenderHandle;
	FDelegateHandle ContentBrowserExtenderHandle;
};
