// Copyright (c) 2026 Isrion Team. All Rights Reserved.

using UnrealBuildTool;

public class IsrionMeshPaintEditor : ModuleRules
{
	public IsrionMeshPaintEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"IsrionMeshPaint",
				"GeometryCore",
				"MeshDescription",
				"StaticMeshDescription",
				"SkeletalMeshDescription"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore",
				"AppFramework",
				"RenderCore",
				"RHI",
				"ImageCore",
				"ImageWrapper",
				"UnrealEd",
				"EditorFramework",
				"InteractiveToolsFramework",
				"EditorInteractiveToolsFramework",
				"StaticMeshEditor",
				"SkeletalMeshEditor",
				"Persona",
				"ToolMenus",
				"AssetTools",
				"AssetRegistry",
				"ContentBrowser",
				"PropertyEditor",
				"Projects",
				"WorkspaceMenuStructure",
				"Json",
				"JsonUtilities",
				"EditorStyle"
			}
		);
	}
}
