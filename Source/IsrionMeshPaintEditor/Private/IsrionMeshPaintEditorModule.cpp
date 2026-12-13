// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#include "IsrionMeshPaintEditorModule.h"
#include "IsrionMeshPaintEditorMode.h"
#include "IsrionMeshPaintModule.h"
#include "ContentBrowserModule.h"
#include "ContentBrowserDelegates.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ISkeletalMeshEditorModule.h"
#include "ISkeletalMeshEditor.h"
#include "IPersonaToolkit.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ToolMenus.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Toolkits/AssetEditorToolkitMenuContext.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "FIsrionMeshPaintEditorModule"

DEFINE_LOG_CATEGORY_STATIC(LogIsrionMeshPaintEditor, Log, All);

void FIsrionMeshPaintEditorModule::StartupModule()
{
	RegisterToolbarExtensions();
	RegisterContentBrowserExtensions();
	UE_LOG(LogIsrionMeshPaintEditor, Log, TEXT("[IsrionMeshPaintEditor] Editor Module Started"));
}

void FIsrionMeshPaintEditorModule::ShutdownModule()
{
	UnregisterToolbarExtensions();

	if (FModuleManager::Get().IsModuleLoaded("ContentBrowser"))
	{
		FContentBrowserModule& ContentBrowserModule = FModuleManager::GetModuleChecked<FContentBrowserModule>("ContentBrowser");
		ContentBrowserModule.GetAllAssetViewContextMenuExtenders().RemoveAll([this](const FContentBrowserMenuExtender_SelectedAssets& Delegate)
		{
			return Delegate.GetHandle() == ContentBrowserExtenderHandle;
		});
	}

	if (GEditor && GLevelEditorModeTools().IsModeActive(UIsrionMeshPaintEditorMode::ModeID))
	{
		GLevelEditorModeTools().DeactivateMode(UIsrionMeshPaintEditorMode::ModeID);
	}
}

void FIsrionMeshPaintEditorModule::RegisterToolbarExtensions()
{
	// 1. Static Mesh Editor Toolbar via ToolMenus (placed right after IsrionAutoRigSection!)
	ToolMenusStartupHandle = UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FIsrionMeshPaintEditorModule::ExtendStaticMeshEditorToolbar)
	);
	if (UToolMenus::Get()->IsMenuRegistered("AssetEditor.StaticMeshEditor.ToolBar"))
	{
		ExtendStaticMeshEditorToolbar();
	}

	// 2. Skeletal Mesh Editor Toolbar via ISkeletalMeshEditorModule
	if (FModuleManager::Get().IsModuleLoaded("SkeletalMeshEditor") || FModuleManager::Get().LoadModule("SkeletalMeshEditor"))
	{
		ISkeletalMeshEditorModule& SkelEditorMod = FModuleManager::GetModuleChecked<ISkeletalMeshEditorModule>("SkeletalMeshEditor");
		ISkeletalMeshEditorModule::FSkeletalMeshEditorToolbarExtender ExtenderDelegate =
			ISkeletalMeshEditorModule::FSkeletalMeshEditorToolbarExtender::CreateLambda(
				[](const TSharedRef<FUICommandList> CommandList, TSharedRef<ISkeletalMeshEditor> SkelEditor)
				{
					TSharedRef<FExtender> Extender = MakeShared<FExtender>();
					Extender->AddToolBarExtension(
						"Asset",
						EExtensionHook::After,
						CommandList,
						FToolBarExtensionDelegate::CreateLambda([WeakEditor = TWeakPtr<ISkeletalMeshEditor>(SkelEditor)](FToolBarBuilder& ToolbarBuilder)
						{
							ToolbarBuilder.AddToolBarButton(
								FUIAction(
									FExecuteAction::CreateLambda([WeakEditor]()
									{
										TSharedPtr<ISkeletalMeshEditor> Ed = WeakEditor.Pin();
										if (!Ed.IsValid()) { return; }
										FEditorModeTools& ModeTools = Ed->GetEditorModeManager();
										if (ModeTools.IsModeActive(UIsrionMeshPaintEditorMode::ModeID))
										{
											ModeTools.DeactivateMode(UIsrionMeshPaintEditorMode::ModeID);
										}
										else
										{
											ModeTools.ActivateMode(UIsrionMeshPaintEditorMode::ModeID);
											if (UIsrionMeshPaintEditorMode* Mode = Cast<UIsrionMeshPaintEditorMode>(ModeTools.GetActiveScriptableMode(UIsrionMeshPaintEditorMode::ModeID)))
											{
												TSharedRef<IPersonaToolkit> PT = Ed->GetPersonaToolkit();
												Mode->SetTargetSkeletalMesh(PT->GetMesh(), PT->GetPreviewMeshComponent());
											}
										}
									}),
									FCanExecuteAction(),
									FIsActionChecked::CreateLambda([WeakEditor]()
									{
										TSharedPtr<ISkeletalMeshEditor> Ed = WeakEditor.Pin();
										return Ed.IsValid() && Ed->GetEditorModeManager().IsModeActive(UIsrionMeshPaintEditorMode::ModeID);
									})
								),
								NAME_None,
								LOCTEXT("SkelMeshPaintBtn", "Isrion Mesh Paint"),
								LOCTEXT("SkelMeshPaintTip", "Включить кисть покраски текстур, PBR и волос на скелетном меше"),
								FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.ColorPicker"),
								EUserInterfaceActionType::ToggleButton
							);
						})
					);
					return Extender;
				}
			);
		SkelMeshToolbarExtenderHandle = ExtenderDelegate.GetHandle();
		SkelEditorMod.GetAllSkeletalMeshEditorToolbarExtenders().Add(ExtenderDelegate);
	}
}

void FIsrionMeshPaintEditorModule::ExtendStaticMeshEditorToolbar()
{
	UToolMenu* ToolBar = UToolMenus::Get()->ExtendMenu("AssetEditor.StaticMeshEditor.ToolBar");
	if (!ToolBar)
	{
		return;
	}

	FToolMenuSection& Section = ToolBar->FindOrAddSection(
		"IsrionMeshPaintSection",
		LOCTEXT("IsrionMeshPaintSection", "Isrion Mesh Paint"),
		FToolMenuInsert("IsrionAutoRigSection", EToolMenuInsertType::After)
	);

	FToolUIAction Action;
	Action.ExecuteAction = FToolMenuExecuteAction::CreateLambda([](const FToolMenuContext& Context)
	{
		if (const UAssetEditorToolkitMenuContext* MenuContext = Context.FindContext<UAssetEditorToolkitMenuContext>())
		{
			if (TSharedPtr<FAssetEditorToolkit> Toolkit = MenuContext->Toolkit.Pin())
			{
				FEditorModeTools& ModeTools = Toolkit->GetEditorModeManager();
				if (ModeTools.IsModeActive(UIsrionMeshPaintEditorMode::ModeID))
				{
					ModeTools.DeactivateMode(UIsrionMeshPaintEditorMode::ModeID);
				}
				else
				{
					ModeTools.ActivateMode(UIsrionMeshPaintEditorMode::ModeID);
					if (UIsrionMeshPaintEditorMode* Mode = Cast<UIsrionMeshPaintEditorMode>(ModeTools.GetActiveScriptableMode(UIsrionMeshPaintEditorMode::ModeID)))
					{
						TArray<UObject*> EditingObjects = MenuContext->GetEditingObjects();
						if (EditingObjects.Num() > 0 && EditingObjects[0])
						{
							if (UStaticMesh* TargetSM = Cast<UStaticMesh>(EditingObjects[0]))
							{
								Mode->SetTargetStaticMesh(TargetSM, nullptr);
							}
						}
					}
				}
			}
		}
	});

	Action.GetActionCheckState = FToolMenuGetActionCheckState::CreateLambda([](const FToolMenuContext& Context) -> ECheckBoxState
	{
		if (const UAssetEditorToolkitMenuContext* MenuContext = Context.FindContext<UAssetEditorToolkitMenuContext>())
		{
			if (TSharedPtr<FAssetEditorToolkit> Toolkit = MenuContext->Toolkit.Pin())
			{
				return Toolkit->GetEditorModeManager().IsModeActive(UIsrionMeshPaintEditorMode::ModeID)
					? ECheckBoxState::Checked
					: ECheckBoxState::Unchecked;
			}
		}
		return ECheckBoxState::Unchecked;
	});

	Section.AddEntry(FToolMenuEntry::InitToolBarButton(
		"IsrionMeshPaintModeToggle",
		FToolUIActionChoice(Action),
		LOCTEXT("MeshPaintToolbarBtn", "Isrion Mesh Paint"),
		LOCTEXT("MeshPaintToolbarTip", "Включить кисть покраски меша, PBR-каналов, бэкапа и студии волос"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.ColorPicker"),
		EUserInterfaceActionType::ToggleButton
	));
}

void FIsrionMeshPaintEditorModule::UnregisterToolbarExtensions()
{
	if (ToolMenusStartupHandle.IsValid())
	{
		UToolMenus::UnRegisterStartupCallback(ToolMenusStartupHandle);
		ToolMenusStartupHandle.Reset();
	}
	if (FModuleManager::Get().IsModuleLoaded("SkeletalMeshEditor") && SkelMeshToolbarExtenderHandle.IsValid())
	{
		ISkeletalMeshEditorModule& SkelEditorMod = FModuleManager::GetModuleChecked<ISkeletalMeshEditorModule>("SkeletalMeshEditor");
		SkelEditorMod.GetAllSkeletalMeshEditorToolbarExtenders().RemoveAll([this](const ISkeletalMeshEditorModule::FSkeletalMeshEditorToolbarExtender& D)
		{
			return D.GetHandle() == SkelMeshToolbarExtenderHandle;
		});
		SkelMeshToolbarExtenderHandle.Reset();
	}
}

void FIsrionMeshPaintEditorModule::RegisterContentBrowserExtensions()
{
	if (!FModuleManager::Get().IsModuleLoaded("ContentBrowser"))
	{
		return;
	}
	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	TArray<FContentBrowserMenuExtender_SelectedAssets>& CBMenuExtenders = ContentBrowserModule.GetAllAssetViewContextMenuExtenders();

	FContentBrowserMenuExtender_SelectedAssets Delegate = FContentBrowserMenuExtender_SelectedAssets::CreateLambda(
		[](const TArray<FAssetData>& SelectedAssets)
		{
			TSharedRef<FExtender> Extender = MakeShared<FExtender>();
			UStaticMesh* FoundSM = nullptr;
			USkeletalMesh* FoundSKM = nullptr;
			for (const FAssetData& AssetData : SelectedAssets)
			{
				if (AssetData.AssetClassPath == UStaticMesh::StaticClass()->GetClassPathName() && !FoundSM)
				{
					FoundSM = Cast<UStaticMesh>(AssetData.GetAsset());
				}
				else if (AssetData.AssetClassPath == USkeletalMesh::StaticClass()->GetClassPathName() && !FoundSKM)
				{
					FoundSKM = Cast<USkeletalMesh>(AssetData.GetAsset());
				}
			}

			if (FoundSM || FoundSKM)
			{
				Extender->AddMenuExtension(
					"CommonAssetActions",
					EExtensionHook::After,
					nullptr,
					FMenuExtensionDelegate::CreateLambda([FoundSM, FoundSKM](FMenuBuilder& MenuBuilder)
					{
						MenuBuilder.BeginSection("IsrionMeshPaint", LOCTEXT("CBPaintSection", "Isrion Mesh Paint"));
						MenuBuilder.AddMenuEntry(
							LOCTEXT("CBPaintLabel", "Isrion Mesh Paint — Раскрасить сетку и волосы"),
							LOCTEXT("CBPaintTip", "Открыть сетку в редакторе с включённым режимом Isrion Mesh Paint"),
							FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.ColorPicker"),
							FUIAction(FExecuteAction::CreateLambda([FoundSM, FoundSKM]()
							{
								if (!GEditor) { return; }
								UObject* TargetAsset = FoundSM ? static_cast<UObject*>(FoundSM) : static_cast<UObject*>(FoundSKM);
								if (UAssetEditorSubsystem* Sub = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
								{
									Sub->OpenEditorForAsset(TargetAsset);
									if (IAssetEditorInstance* Inst = Sub->FindEditorForAsset(TargetAsset, false))
									{
										FAssetEditorToolkit* Toolkit = static_cast<FAssetEditorToolkit*>(Inst);
										FEditorModeTools& ModeTools = Toolkit->GetEditorModeManager();
										if (!ModeTools.IsModeActive(UIsrionMeshPaintEditorMode::ModeID))
										{
											ModeTools.ActivateMode(UIsrionMeshPaintEditorMode::ModeID);
										}
										if (UIsrionMeshPaintEditorMode* Mode = Cast<UIsrionMeshPaintEditorMode>(ModeTools.GetActiveScriptableMode(UIsrionMeshPaintEditorMode::ModeID)))
										{
											if (FoundSM)
											{
												Mode->SetTargetStaticMesh(FoundSM, nullptr);
											}
											else if (FoundSKM)
											{
												Mode->SetTargetSkeletalMesh(FoundSKM, nullptr);
											}
										}
									}
								}
							}))
						);
						MenuBuilder.EndSection();
					})
				);
			}
			return Extender;
		}
	);
	ContentBrowserExtenderHandle = Delegate.GetHandle();
	CBMenuExtenders.Add(Delegate);
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FIsrionMeshPaintEditorModule, IsrionMeshPaintEditor)
