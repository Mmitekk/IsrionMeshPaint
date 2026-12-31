// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#include "IsrionMeshPaintEditorMode.h"
#include "IsrionMeshPaintEditorToolkit.h"
#include "IsrionMeshPaintModule.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/MeshComponent.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "EditorModeManager.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "IStaticMeshEditor.h"
#include "ISkeletalMeshEditor.h"
#include "IPersonaToolkit.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "SceneManagement.h"
#include "PrimitiveDrawingUtils.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "UIsrionMeshPaintEditorMode"

const FEditorModeID UIsrionMeshPaintEditorMode::ModeID = TEXT("EM_IsrionMeshPaint");

UIsrionMeshPaintEditorMode::UIsrionMeshPaintEditorMode()
{
	Info = FEditorModeInfo(
		ModeID,
		LOCTEXT("MeshPaintModeName", "Isrion Mesh Paint"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "MeshPaint.Brush"),
		true
	);

	// 12 curated starter swatches (skin, hair, cloth, leather, gold, steel)
	CustomPalette = {
		FLinearColor(0.76f, 0.56f, 0.45f, 1.0f), // Warm Skin
		FLinearColor(0.58f, 0.40f, 0.31f, 1.0f), // Tan Skin
		FLinearColor(0.06f, 0.36f, 0.85f, 1.0f), // Lucia Blue
		FLinearColor(0.18f, 0.12f, 0.09f, 1.0f), // Dark Leather
		FLinearColor(0.32f, 0.21f, 0.14f, 1.0f), // Brown Leather
		FLinearColor(0.03f, 0.03f, 0.035f, 1.0f),// Raven Black
		FLinearColor(0.08f, 0.05f, 0.04f, 1.0f), // Espresso Hair
		FLinearColor(0.18f, 0.09f, 0.05f, 1.0f), // Chestnut
		FLinearColor(0.65f, 0.50f, 0.16f, 1.0f), // Brass / Gold
		FLinearColor(0.55f, 0.57f, 0.60f, 1.0f), // Steel
		FLinearColor(0.86f, 0.86f, 0.86f, 1.0f), // Linen White
		FLinearColor(0.45f, 0.06f, 0.06f, 1.0f)  // Crimson
	};

	HairSettings.ApplyPreset(EIsrionHairPreset::EspressoBrown);
	StatusMessage = TEXT("Наведите курсор на меш: ЛКМ — рисовать, Shift+ЛКМ — пипетка, Ctrl+ЛКМ — точка штампа, Alt+ЛКМ — вращать камеру.");
}

void UIsrionMeshPaintEditorMode::Enter()
{
	Super::Enter();
	bIsPainting = false;
	bHoverHitValid = false;
	bHasLastView = false;

	// Auto-bind currently edited StaticMesh or SkeletalMesh if mode was entered directly without explicit SetTarget call
	if (!TargetStaticMesh.IsValid() && !TargetSkeletalMesh.IsValid() && GEditor)
	{
		if (UAssetEditorSubsystem* Sub = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			for (UObject* Asset : Sub->GetAllEditedAssets())
			{
				if (!Asset) { continue; }
				IAssetEditorInstance* Inst = Sub->FindEditorForAsset(Asset, false);
				if (!Inst) { continue; }
				FAssetEditorToolkit* AssetTK = static_cast<FAssetEditorToolkit*>(Inst);
				if (&AssetTK->GetEditorModeManager() != GetModeManager()) { continue; }
				if (UStaticMesh* SM = Cast<UStaticMesh>(Asset))
				{
					IStaticMeshEditor* SMEd = static_cast<IStaticMeshEditor*>(Inst);
					SetTargetStaticMesh(SM, SMEd ? SMEd->GetStaticMeshComponent() : nullptr);
					break;
				}
				if (USkeletalMesh* SKM = Cast<USkeletalMesh>(Asset))
				{
					ISkeletalMeshEditor* SKMEd = static_cast<ISkeletalMeshEditor*>(Inst);
					UMeshComponent* PreviewComp = SKMEd ? SKMEd->GetPersonaToolkit()->GetPreviewMeshComponent() : nullptr;
					SetTargetSkeletalMesh(SKM, PreviewComp);
					break;
				}
			}
		}
	}
}

void UIsrionMeshPaintEditorMode::Exit()
{
	if (bIsPainting)
	{
		Canvas.EndStroke();
		bIsPainting = false;
	}
	if (Canvas.HasUncommittedChanges())
	{
		FString AutoCommitMsg;
		Canvas.CommitBuffersToSourceTextures(false, AutoCommitMsg);
	}
	Canvas.DetachLivePreviewFromComponent(TargetPreviewComp.Get());
	Super::Exit();
}

void UIsrionMeshPaintEditorMode::CreateToolkit()
{
	Toolkit = MakeShared<FIsrionMeshPaintEditorToolkit>();
}

UObject* UIsrionMeshPaintEditorMode::GetTargetMeshAsset() const
{
	if (TargetStaticMesh.IsValid()) { return TargetStaticMesh.Get(); }
	if (TargetSkeletalMesh.IsValid()) { return TargetSkeletalMesh.Get(); }
	return nullptr;
}

void UIsrionMeshPaintEditorMode::EnsurePreviewCompBound()
{
	if (TargetPreviewComp.IsValid())
	{
		return;
	}

	// 1. Exact Asset Editor Preview Component lookup (never grabs thumbnails or level instances!)
	if (GEditor)
	{
		if (UAssetEditorSubsystem* Sub = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			if (TargetStaticMesh.IsValid())
			{
				if (IAssetEditorInstance* Inst = Sub->FindEditorForAsset(TargetStaticMesh.Get(), false))
				{
					if (IStaticMeshEditor* SMEd = static_cast<IStaticMeshEditor*>(Inst))
					{
						if (UStaticMeshComponent* Comp = SMEd->GetStaticMeshComponent())
						{
							TargetPreviewComp = Comp;
							return;
						}
					}
				}
			}
			else if (TargetSkeletalMesh.IsValid())
			{
				if (IAssetEditorInstance* Inst = Sub->FindEditorForAsset(TargetSkeletalMesh.Get(), false))
				{
					if (ISkeletalMeshEditor* SKMEd = static_cast<ISkeletalMeshEditor*>(Inst))
					{
						if (UDebugSkelMeshComponent* Comp = SKMEd->GetPersonaToolkit()->GetPreviewMeshComponent())
						{
							TargetPreviewComp = Comp;
							return;
						}
					}
				}
			}
		}
	}

	// 2. Fallback: find matching component in the active mode's viewport world
	UWorld* PreferredWorld = Owner ? Owner->GetWorld() : nullptr;
	if (!PreferredWorld && Owner)
	{
		if (FEditorViewportClient* VC = Owner->GetFocusedViewportClient())
		{
			PreferredWorld = VC->GetWorld();
		}
	}

	if (TargetStaticMesh.IsValid())
	{
		UStaticMesh* SM = TargetStaticMesh.Get();
		for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
		{
			UWorld* W = It->GetWorld();
			if (!W || It->GetStaticMesh() != SM) { continue; }
			if (W == PreferredWorld || W->WorldType == EWorldType::EditorPreview)
			{
				TargetPreviewComp = *It;
				if (W == PreferredWorld) { break; }
			}
		}
	}
	else if (TargetSkeletalMesh.IsValid())
	{
		USkeletalMesh* SKM = TargetSkeletalMesh.Get();
		for (TObjectIterator<USkeletalMeshComponent> It; It; ++It)
		{
			UWorld* W = It->GetWorld();
			if (!W || It->GetSkeletalMeshAsset() != SKM) { continue; }
			if (W == PreferredWorld || W->WorldType == EWorldType::EditorPreview)
			{
				TargetPreviewComp = *It;
				if (W == PreferredWorld) { break; }
			}
		}
	}
}

void UIsrionMeshPaintEditorMode::SetTargetStaticMesh(UStaticMesh* InStaticMesh, UMeshComponent* InPreviewComp)
{
	Canvas.DetachLivePreviewFromComponent(TargetPreviewComp.Get());
	TargetSkeletalMesh.Reset();
	TargetStaticMesh = InStaticMesh;
	TargetPreviewComp = InPreviewComp;
	bHasCloneSource = false;

	EnsurePreviewCompBound();
	MeshCache.BuildFromStaticMesh(InStaticMesh);
	if (MeshCache.IsValid())
	{
		const float MaxDim = static_cast<float>(MeshCache.GetBounds().GetSize().GetMax());
		BrushSettings.BrushRadiusCm = FMath::Clamp(MaxDim * 0.045f, 1.5f, 12.0f);
	}
	RefreshSlotsAndLoad(0);
	InvalidateAssociatedViewports();
}

void UIsrionMeshPaintEditorMode::SetTargetSkeletalMesh(USkeletalMesh* InSkeletalMesh, UMeshComponent* InPreviewComp)
{
	Canvas.DetachLivePreviewFromComponent(TargetPreviewComp.Get());
	TargetStaticMesh.Reset();
	TargetSkeletalMesh = InSkeletalMesh;
	TargetPreviewComp = InPreviewComp;
	bHasCloneSource = false;

	EnsurePreviewCompBound();
	MeshCache.BuildFromSkeletalMesh(InSkeletalMesh);
	if (MeshCache.IsValid())
	{
		const float MaxDim = static_cast<float>(MeshCache.GetBounds().GetSize().GetMax());
		BrushSettings.BrushRadiusCm = FMath::Clamp(MaxDim * 0.045f, 1.5f, 12.0f);
	}
	RefreshSlotsAndLoad(0);
	InvalidateAssociatedViewports();
}

void UIsrionMeshPaintEditorMode::RefreshSlotsAndLoad(int32 PreferredSlotIdx)
{
	Canvas.DetachLivePreviewFromComponent(TargetPreviewComp.Get());
	UObject* Asset = GetTargetMeshAsset();
	if (!Asset)
	{
		DiscoveredSlots.Reset();
		Canvas.Reset();
		StatusMessage = TEXT("Меш не выбран.");
		return;
	}

	FIsrionTextureCanvas::DiscoverMaterialSlots(Asset, DiscoveredSlots);
	if (DiscoveredSlots.Num() == 0)
	{
		Canvas.Reset();
		StatusMessage = TEXT("У меша нет слотов материалов.");
		return;
	}

	ActiveSlotIndex = DiscoveredSlots.IsValidIndex(PreferredSlotIdx) ? PreferredSlotIdx : 0;
	if (Canvas.LoadSlot(Asset, DiscoveredSlots[ActiveSlotIndex], StatusMessage))
	{
		EnsurePreviewCompBound();
		Canvas.AttachLivePreviewToComponent(TargetPreviewComp.Get(), DiscoveredSlots);
	}
	if (Toolkit.IsValid())
	{
		static_cast<FIsrionMeshPaintEditorToolkit*>(Toolkit.Get())->RefreshSlotComboOptions();
	}
}

void UIsrionMeshPaintEditorMode::SelectMaterialSlot(int32 SlotIdx)
{
	if (DiscoveredSlots.IsValidIndex(SlotIdx) && SlotIdx != ActiveSlotIndex)
	{
		if (Canvas.HasUncommittedChanges())
		{
			FString CommitMsg;
			Canvas.CommitBuffersToSourceTextures(false, CommitMsg);
		}
		Canvas.DetachLivePreviewFromComponent(TargetPreviewComp.Get());
		ActiveSlotIndex = SlotIdx;
		if (Canvas.LoadSlot(GetTargetMeshAsset(), DiscoveredSlots[ActiveSlotIndex], StatusMessage))
		{
			EnsurePreviewCompBound();
			Canvas.AttachLivePreviewToComponent(TargetPreviewComp.Get(), DiscoveredSlots);
		}
		InvalidateAssociatedViewports();
	}
}

void UIsrionMeshPaintEditorMode::SetActiveColor(const FLinearColor& NewColor)
{
	BrushSettings.PaintColor = NewColor;
	BrushSettings.PaintColor.A = 1.0f;

	// Record in recent colors (unique, max 8)
	RecentColors.RemoveAll([&](const FLinearColor& C) { return C.Equals(BrushSettings.PaintColor, 0.01f); });
	RecentColors.Insert(BrushSettings.PaintColor, 0);
	if (RecentColors.Num() > 8)
	{
		RecentColors.SetNum(8);
	}
}

void UIsrionMeshPaintEditorMode::AddColorToPalette(const FLinearColor& Color)
{
	FLinearColor C = Color;
	C.A = 1.0f;
	if (!CustomPalette.ContainsByPredicate([&](const FLinearColor& E) { return E.Equals(C, 0.01f); }))
	{
		CustomPalette.Add(C);
	}
}

bool UIsrionMeshPaintEditorMode::HasBackupOnDisk() const
{
	return Canvas.HasBackupOnDisk(GetTargetMeshAsset());
}

bool UIsrionMeshPaintEditorMode::CreateBackup(FString& OutMsg)
{
	const bool bOk = Canvas.CreateBackup(GetTargetMeshAsset(), OutMsg);
	StatusMessage = OutMsg;
	return bOk;
}

bool UIsrionMeshPaintEditorMode::RestoreFromBackup(FString& OutMsg)
{
	const bool bOk = Canvas.RestoreFromBackup(GetTargetMeshAsset(), OutMsg);
	StatusMessage = OutMsg;
	RefreshSlotsAndLoad(ActiveSlotIndex);
	InvalidateAssociatedViewports();
	return bOk;
}

bool UIsrionMeshPaintEditorMode::CreateWorkingCopy(FString& OutMsg)
{
	const bool bOk = Canvas.CreateWorkingCopy(GetTargetMeshAsset(), ActiveSlotIndex, OutMsg);
	StatusMessage = OutMsg;
	if (bOk)
	{
		RefreshSlotsAndLoad(ActiveSlotIndex);
	}
	InvalidateAssociatedViewports();
	return bOk;
}

bool UIsrionMeshPaintEditorMode::SavePaintedTextures(FString& OutMsg)
{
	const bool bOk = Canvas.CommitBuffersToSourceTextures(true, OutMsg);
	StatusMessage = OutMsg;
	return bOk;
}

bool UIsrionMeshPaintEditorMode::FillActiveSlotNow(FString& OutMsg)
{
	if (!Canvas.IsLoaded())
	{
		OutMsg = TEXT("В активном слоте нет редактируемых текстур.");
		StatusMessage = OutMsg;
		return false;
	}
	if (Canvas.FillMaterialSlot(MeshCache, BrushSettings))
	{
		OutMsg = FString::Printf(TEXT("Слот [%d] полностью залит выбранным цветом/PBR."), ActiveSlotIndex);
		StatusMessage = OutMsg;
		InvalidateAssociatedViewports();
		return true;
	}
	OutMsg = TEXT("Не найдено треугольников в активном слоте для заливки.");
	StatusMessage = OutMsg;
	return false;
}

FString UIsrionMeshPaintEditorMode::GetActiveToolHint() const
{
	switch (BrushSettings.ActiveTool)
	{
	case EIsrionPaintTool::Brush:            return TEXT("Кисть: зажмите ЛКМ на модели и ведите курсор.");
	case EIsrionPaintTool::CloneStamp:       return bHasCloneSource
		? TEXT("Штамп: источник задан (бирюзовая звезда). Ведите ЛКМ по пятну.")
		: TEXT("Штамп: сначала зажмите Ctrl+ЛКМ по чистому участку, затем рисуйте ЛКМ.");
	case EIsrionPaintTool::HealInpaint:      return TEXT("Лечить: ведите ЛКМ по пятнам или чёрным полосам Normal Map — затянет цветом кожи/ткани и разгладит шов.");
	case EIsrionPaintTool::SmudgeBlur:       return TEXT("Смягчить: ведите ЛКМ по стыкам — сглаживает границы цвета и рельеф Normal Map.");
	case EIsrionPaintTool::Eyedropper:       return TEXT("Пипетка: кликните ЛКМ по модели (или Shift+ЛКМ в любом инструменте).");
	case EIsrionPaintTool::EraseToBackup:    return TEXT("Ластик: ведите ЛКМ, чтобы вернуть область к исходной текстуре.");
	case EIsrionPaintTool::Freckles:         return TEXT("Веснушки: кликайте или мягко ведите ЛКМ по носу и щекам (для обеих щёк сразу включите «Симметрия X»).");
	case EIsrionPaintTool::Blush:            return TEXT("Румяна: мягко водите ЛКМ по яблочкам щёк и носу — воздушный аэрограф сохраняет кожу и веснушки (включите «Симметрия X»).");
	case EIsrionPaintTool::FillUVIsland:     return TEXT("Залить UV: кликните ЛКМ по сегменту сетки (UV-острову).");
	case EIsrionPaintTool::FillColorWand:    return TEXT("По цвету: кликните ЛКМ по участку — зальёт схожий цвет в пределах допуска.");
	case EIsrionPaintTool::FillMaterialSlot: return TEXT("Весь слот: кликните по мешу или нажмите кнопку «Весь слот».");
	case EIsrionPaintTool::HairStrandBrush:  return TEXT("Кисть прядей: ведите ЛКМ по волосам для ручной прорисовки волосков.");
	case EIsrionPaintTool::HairMaskBrush:    return TEXT("Кисть маски: ЛКМ — отметить волосы розовым, Shift+ЛКМ — стереть маску.");
	case EIsrionPaintTool::HairAutoMask:     return TEXT("Авто-маска: кликните ЛКМ по волосам на модели, чтобы выделить их по цвету.");
	default:                                 return TEXT("ЛКМ — действие, Alt+ЛКМ — вращать камеру.");
	}
}

bool UIsrionMeshPaintEditorMode::Undo()
{
	const bool bOk = Canvas.Undo();
	if (bOk)
	{
		StatusMessage = TEXT("Отменено (Ctrl+Z).");
		InvalidateAssociatedViewports();
	}
	return bOk;
}

bool UIsrionMeshPaintEditorMode::Redo()
{
	const bool bOk = Canvas.Redo();
	if (bOk)
	{
		StatusMessage = TEXT("Повторено (Ctrl+Y).");
		InvalidateAssociatedViewports();
	}
	return bOk;
}

void UIsrionMeshPaintEditorMode::SelectHairPreset(EIsrionHairPreset NewPreset)
{
	HairSettings.ApplyPreset(NewPreset);
}

bool UIsrionMeshPaintEditorMode::ApplyHairStudio(FString& OutMsg)
{
	const bool bOk = Canvas.ApplyHairStudioEffect(MeshCache, HairSettings, OutMsg);
	StatusMessage = OutMsg;
	InvalidateAssociatedViewports();
	return bOk;
}

bool UIsrionMeshPaintEditorMode::ResetHairToBackup(FString& OutMsg)
{
	const bool bOk = Canvas.ResetHairToBackup(OutMsg);
	StatusMessage = OutMsg;
	InvalidateAssociatedViewports();
	return bOk;
}

bool UIsrionMeshPaintEditorMode::UpgradeHairShader(FString& OutMsg)
{
	UMaterialInterface* NewMat = Canvas.UpgradeToRealisticHairMaterial(GetTargetMeshAsset(), ActiveSlotIndex, OutMsg);
	StatusMessage = OutMsg;
	if (NewMat && TargetPreviewComp.IsValid())
	{
		Canvas.AttachLivePreviewToComponent(TargetPreviewComp.Get(), DiscoveredSlots);
	}
	InvalidateAssociatedViewports();
	return NewMat != nullptr;
}

void UIsrionMeshPaintEditorMode::ClearHairMask()
{
	Canvas.ClearHairMask();
	StatusMessage = TEXT("Маска волос очищена.");
	InvalidateAssociatedViewports();
}

void UIsrionMeshPaintEditorMode::SetShowHairMaskOverlay(bool bShow)
{
	Canvas.SetShowHairMaskOverlay(bShow);
	InvalidateAssociatedViewports();
}

void UIsrionMeshPaintEditorMode::InvalidateAssociatedViewports()
{
	if (Owner)
	{
		if (FEditorViewportClient* VC = Owner->GetFocusedViewportClient())
		{
			VC->Invalidate();
		}
	}
	if (GEditor)
	{
		GEditor->RedrawAllViewports(false);
	}
}

FTransform UIsrionMeshPaintEditorMode::GetTargetWorldTransform() const
{
	return TargetPreviewComp.IsValid() ? TargetPreviewComp->GetComponentTransform() : FTransform::Identity;
}

bool UIsrionMeshPaintEditorMode::RaycastScreenPos(
	FEditorViewportClient* ViewportClient,
	int32 X,
	int32 Y,
	FVector& OutLocalPos,
	FVector& OutLocalNorm,
	FVector2D& OutUV,
	int32& OutTriIdx) const
{
	if (!ViewportClient || !MeshCache.IsValid())
	{
		return false;
	}

	FVector RayOrigin = FVector::ZeroVector;
	FVector RayDir = FVector::ForwardVector;
	if (ViewportClient->Viewport)
	{
		// UE's own cursor deprojection accounts for DPI scale, screen percentage, and active viewport rect!
		const FViewportCursorLocation Cursor = ViewportClient->GetCursorWorldLocationFromMousePos();
		RayOrigin = Cursor.GetOrigin();
		RayDir = Cursor.GetDirection().GetSafeNormal();
	}
	else if (bHasLastView && LastViewRect.Width() > 0 && LastViewRect.Height() > 0)
	{
		FSceneView::DeprojectScreenToWorld(
			FVector2D(float(X), float(Y)),
			LastViewRect,
			LastViewMatrices.GetViewToWorld(),
			LastViewMatrices.GetClipToView(),
			RayOrigin,
			RayDir);
		RayDir.Normalize();
	}
	else
	{
		return false;
	}

	const FTransform TM = GetTargetWorldTransform();
	const FVector LocalOrig = TM.InverseTransformPosition(RayOrigin);
	const FVector LocalDir = TM.InverseTransformVectorNoScale(RayDir).GetSafeNormal();
	return MeshCache.RaycastMesh(LocalOrig, LocalDir, -1, OutLocalPos, OutLocalNorm, OutUV, OutTriIdx);
}

void UIsrionMeshPaintEditorMode::HandlePrimaryPress(
	const FVector& LocalPos,
	const FVector& LocalNorm,
	const FVector2D& HitUV,
	int32 HitTriIdx,
	bool bShiftDown,
	bool bCtrlDown)
{
	if (MeshCache.GetTriangles().IsValidIndex(HitTriIdx))
	{
		const int32 HitSlot = MeshCache.GetTriangles()[HitTriIdx].MaterialIndex;
		// Skip slot reload if HitSlot already shares the active BaseColor atlas (e.g. Lucia Body Slot 0 + DressCloth Slot 3!)
		if (HitSlot != ActiveSlotIndex && !Canvas.SharesBaseColorWithSlot(HitSlot) && DiscoveredSlots.IsValidIndex(HitSlot))
		{
			if (DiscoveredSlots[HitSlot].IsEditable())
			{
				SelectMaterialSlot(HitSlot);
			}
			else
			{
				StatusMessage = FString::Printf(TEXT("Слот [%d] не имеет текстур для покраски. Выберите слот с текстурами выше."), HitSlot);
				return;
			}
		}
	}

	if (!Canvas.IsLoaded())
	{
		StatusMessage = TEXT("В активном слоте нет редактируемых текстур. Переключите «Слот» вверху панели.");
		return;
	}

	if (Canvas.IsParametricMode())
	{
		StatusMessage = TEXT("Этот слот — параметрический шейдер (без BaseColor-текстуры, альфа-маска защищена). Настройте цвет и блеск во вкладке «Волосы» → «Применить реализм волос»!");
		return;
	}

	if (bCtrlDown)
	{
		bHasCloneSource = true;
		CloneSourceLocalPos = LocalPos;
		StatusMessage = TEXT("Точка источника клон-штампа задана (бирюзовая звезда). Отпустите Ctrl и закрашивайте пятно ЛКМ.");
		return;
	}

	if (bShiftDown && BrushSettings.ActiveTool != EIsrionPaintTool::HairMaskBrush)
	{
		FLinearColor PickedCol;
		float PickedRough = 0.5f, PickedMet = 0.0f, PickedAO = 1.0f;
		if (Canvas.SampleSurfaceAtHit(MeshCache, HitUV, PickedCol, PickedRough, PickedMet, PickedAO))
		{
			SetActiveColor(PickedCol);
			BrushSettings.TargetRoughness = PickedRough;
			BrushSettings.TargetMetallic = PickedMet;
			BrushSettings.TargetAO = PickedAO;
			StatusMessage = FString::Printf(TEXT("Пипетка: R=%.2f G=%.2f B=%.2f | Rough=%.2f Met=%.2f"),
				PickedCol.R, PickedCol.G, PickedCol.B, PickedRough, PickedMet);
		}
		return;
	}

	switch (BrushSettings.ActiveTool)
	{
	case EIsrionPaintTool::Eyedropper:
	{
		FLinearColor PickedCol;
		float PickedRough = 0.5f, PickedMet = 0.0f, PickedAO = 1.0f;
		if (Canvas.SampleSurfaceAtHit(MeshCache, HitUV, PickedCol, PickedRough, PickedMet, PickedAO))
		{
			SetActiveColor(PickedCol);
			BrushSettings.TargetRoughness = PickedRough;
			BrushSettings.TargetMetallic = PickedMet;
			BrushSettings.TargetAO = PickedAO;
			StatusMessage = FString::Printf(TEXT("Цвет взят: Rough=%.2f Met=%.2f"), PickedRough, PickedMet);
		}
		break;
	}
	case EIsrionPaintTool::HairAutoMask:
	{
		const int32 FoundPx = Canvas.AutoDetectHairMaskByColor(MeshCache, HitUV, BrushSettings.ColorWandTolerance);
		Canvas.SetShowHairMaskOverlay(true);
		HairSettings.bRestrictToHairMask = true;
		StatusMessage = FString::Printf(TEXT("Авто-маска волос: выделено %d пикс. (подсвечены розовым)."), FoundPx);
		break;
	}
	case EIsrionPaintTool::FillUVIsland:
		if (Canvas.FillUVIsland(MeshCache, HitTriIdx, BrushSettings))
		{
			StatusMessage = TEXT("UV-остров залит.");
		}
		else
		{
			StatusMessage = TEXT("Не удалось залить UV-остров.");
		}
		break;

	case EIsrionPaintTool::FillColorWand:
		if (Canvas.FillColorWand(MeshCache, HitUV, HitTriIdx, BrushSettings))
		{
			StatusMessage = TEXT("Связная область по цвету залита.");
		}
		else
		{
			StatusMessage = TEXT("Область по цвету не найдена.");
		}
		break;

	case EIsrionPaintTool::FillMaterialSlot:
		if (Canvas.FillMaterialSlot(MeshCache, BrushSettings))
		{
			StatusMessage = TEXT("Текущий слот материала залит.");
		}
		break;

	default:
	{
		if (BrushSettings.ActiveTool == EIsrionPaintTool::CloneStamp && !bHasCloneSource)
		{
			StatusMessage = TEXT("Сначала задайте образец для штампа: зажмите Ctrl и кликните ЛКМ по чистому участку текстуры!");
			return;
		}
		Canvas.BeginStroke();
		bIsPainting = true;
		bCloneAnchorSetForStroke = true;
		CloneStrokeAnchorLocalPos = LocalPos;
		LastStrokeLocalPos = LocalPos;
		const FVector CloneOffset = bHasCloneSource ? (CloneSourceLocalPos - CloneStrokeAnchorLocalPos) : FVector::ZeroVector;
		Canvas.ApplyBrushStroke3D(
			MeshCache, LocalPos, LocalNorm, FVector::ZeroVector,
			BrushSettings, bHasCloneSource, CloneOffset, bShiftDown);
		break;
	}
	}
}

void UIsrionMeshPaintEditorMode::PaintStrokeTo(const FVector& TargetLocalPos, const FVector& TargetLocalNorm, bool bShiftDown)
{
	const FVector Delta3D = TargetLocalPos - LastStrokeLocalPos;
	const float Dist = static_cast<float>(Delta3D.Size());
	if (BrushSettings.ActiveTool == EIsrionPaintTool::Freckles)
	{
		const float FreckleStep = FMath::Max(0.30f, BrushSettings.BrushRadiusCm * 0.55f);
		if (Dist < FreckleStep)
		{
			return;
		}
		const int32 Steps = FMath::Clamp(FMath::FloorToInt(Dist / FreckleStep), 1, 12);
		for (int32 s = 1; s <= Steps; ++s)
		{
			const float T = static_cast<float>(s) / static_cast<float>(Steps);
			const FVector P = FMath::Lerp(LastStrokeLocalPos, TargetLocalPos, T);
			Canvas.ApplyBrushStroke3D(
				MeshCache, P, TargetLocalNorm, Delta3D,
				BrushSettings, false, FVector::ZeroVector, bShiftDown);
		}
		LastStrokeLocalPos = TargetLocalPos;
		return;
	}
	const float StepSize = (BrushSettings.ActiveTool == EIsrionPaintTool::Blush)
		? FMath::Max(0.08f, BrushSettings.BrushRadiusCm * 0.35f)
		: FMath::Max(0.005f, BrushSettings.BrushRadiusCm * 0.30f);
	const int32 MaxSteps = (BrushSettings.ActiveTool == EIsrionPaintTool::Blush) ? 18 : 48;
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(Dist / StepSize), 1, MaxSteps);
	const FVector CloneOffset = bHasCloneSource ? (CloneSourceLocalPos - CloneStrokeAnchorLocalPos) : FVector::ZeroVector;

	for (int32 s = 1; s <= Steps; ++s)
	{
		const float T = static_cast<float>(s) / static_cast<float>(Steps);
		const FVector P = FMath::Lerp(LastStrokeLocalPos, TargetLocalPos, T);
		Canvas.ApplyBrushStroke3D(
			MeshCache, P, TargetLocalNorm, Delta3D,
			BrushSettings, bHasCloneSource, CloneOffset, bShiftDown);
	}
	LastStrokeLocalPos = TargetLocalPos;
}

void UIsrionMeshPaintEditorMode::Render(const FSceneView* View, FViewport* Viewport, FPrimitiveDrawInterface* PDI)
{
	Super::Render(View, Viewport, PDI);
	if (View)
	{
		LastViewMatrices = View->ViewMatrices;
		LastViewRect = View->UnconstrainedViewRect;
		bHasLastView = true;
	}
	if (!TargetPreviewComp.IsValid() && Canvas.IsLoaded())
	{
		EnsurePreviewCompBound();
		if (TargetPreviewComp.IsValid())
		{
			Canvas.AttachLivePreviewToComponent(TargetPreviewComp.Get(), DiscoveredSlots);
		}
	}

	if (!PDI)
	{
		return;
	}

	const FTransform TM = GetTargetWorldTransform();

	if (bHasCloneSource)
	{
		const FVector WorldClone = TM.TransformPosition(CloneSourceLocalPos);
		DrawWireStar(PDI, WorldClone, 2.2f, FLinearColor(0.05f, 0.95f, 1.0f), SDPG_Foreground);
	}

	if (bHoverHitValid)
	{
		const FVector WorldPos = TM.TransformPosition(HoverLocalPos);
		const FVector WorldNorm = TM.TransformVectorNoScale(HoverLocalNorm).GetSafeNormal();
		FVector Axis1, Axis2;
		WorldNorm.FindBestAxisVectors(Axis1, Axis2);

		FLinearColor RingCol = BrushSettings.PaintColor;
		if (BrushSettings.ActiveTool == EIsrionPaintTool::CloneStamp)      { RingCol = FLinearColor(0.05f, 0.95f, 1.0f); }
		else if (BrushSettings.ActiveTool == EIsrionPaintTool::HealInpaint) { RingCol = FLinearColor(0.25f, 1.0f, 0.45f); }
		else if (BrushSettings.ActiveTool == EIsrionPaintTool::HairMaskBrush) { RingCol = FLinearColor(1.0f, 0.25f, 0.85f); }
		else if (BrushSettings.ActiveTool == EIsrionPaintTool::EraseToBackup) { RingCol = FLinearColor(1.0f, 0.45f, 0.15f); }
		else if (BrushSettings.ActiveTool == EIsrionPaintTool::Freckles)      { RingCol = FLinearColor(0.95f, 0.62f, 0.22f); }
		else if (BrushSettings.ActiveTool == EIsrionPaintTool::Blush)         { RingCol = FLinearColor(1.0f, 0.42f, 0.54f); }

		const float Scale = static_cast<float>(TM.GetScale3D().GetMax());
		const float RingOffset = FMath::Clamp(BrushSettings.BrushRadiusCm * 0.15f, 0.012f, 0.12f);
		DrawCircle(PDI, WorldPos + WorldNorm * RingOffset, Axis1, Axis2, RingCol, BrushSettings.BrushRadiusCm * Scale, 36, SDPG_Foreground, 0.0f);
		PDI->DrawLine(WorldPos, WorldPos + WorldNorm * (FMath::Max(0.03f, BrushSettings.BrushRadiusCm * 0.45f) * Scale), RingCol, SDPG_Foreground, 0.0f);
	}
}

void UIsrionMeshPaintEditorMode::DrawHUD(FEditorViewportClient* ViewportClient, FViewport* Viewport, const FSceneView* View, FCanvas* CanvasHUD)
{
	Super::DrawHUD(ViewportClient, Viewport, View, CanvasHUD);
	if (!CanvasHUD || !GEngine)
	{
		return;
	}

	UFont* Font = GEngine->GetSmallFont();
	const FString HudLine = FString::Printf(
		TEXT("Isrion Mesh Paint | R=%.2f см  Сила=%.0f%% | ЛКМ: Рисовать | Alt+ЛКМ: Камера | Shift+ЛКМ: Пипетка | Ctrl+ЛКМ: Штамп | [/]: Размер | Ctrl+Z/S"),
		BrushSettings.BrushRadiusCm, BrushSettings.BrushStrength * 100.0f);
	FCanvasTextItem TextItem(FVector2D(16.0, CanvasHUD->GetRenderTarget()->GetSizeXY().Y - 34.0), FText::FromString(HudLine), Font, FLinearColor(0.95f, 0.95f, 0.95f));
	TextItem.EnableShadow(FLinearColor::Black);
	CanvasHUD->DrawItem(TextItem);
}

bool UIsrionMeshPaintEditorMode::MouseMove(FEditorViewportClient* ViewportClient, FViewport* Viewport, int32 x, int32 y)
{
	if (bIsPainting && ViewportClient && Viewport)
	{
		if (!Viewport->KeyState(EKeys::LeftMouseButton))
		{
			bIsPainting = false;
			bCloneAnchorSetForStroke = false;
			Canvas.EndStroke();
			ViewportClient->Invalidate();
			return false;
		}
		bHoverHitValid = RaycastScreenPos(ViewportClient, x, y, HoverLocalPos, HoverLocalNorm, HoverUV, HoverTriIdx);
		if (bHoverHitValid)
		{
			const bool bShiftDown = Viewport->KeyState(EKeys::LeftShift) || Viewport->KeyState(EKeys::RightShift);
			PaintStrokeTo(HoverLocalPos, HoverLocalNorm, bShiftDown);
		}
		ViewportClient->Invalidate();
		return true;
	}

	bHoverHitValid = RaycastScreenPos(ViewportClient, x, y, HoverLocalPos, HoverLocalNorm, HoverUV, HoverTriIdx);
	if (ViewportClient)
	{
		ViewportClient->Invalidate();
	}
	return false;
}

bool UIsrionMeshPaintEditorMode::CapturedMouseMove(FEditorViewportClient* InViewportClient, FViewport* InViewport, int32 InMouseX, int32 InMouseY)
{
	if (!InViewportClient || !InViewport || !bIsPainting)
	{
		return false;
	}
	if (!InViewport->KeyState(EKeys::LeftMouseButton))
	{
		bIsPainting = false;
		bCloneAnchorSetForStroke = false;
		Canvas.EndStroke();
		InViewportClient->Invalidate();
		return false;
	}

	bHoverHitValid = RaycastScreenPos(InViewportClient, InMouseX, InMouseY, HoverLocalPos, HoverLocalNorm, HoverUV, HoverTriIdx);
	if (bHoverHitValid)
	{
		const bool bShiftDown = InViewport->KeyState(EKeys::LeftShift) || InViewport->KeyState(EKeys::RightShift);
		PaintStrokeTo(HoverLocalPos, HoverLocalNorm, bShiftDown);
	}
	InViewportClient->Invalidate();
	return true;
}

bool UIsrionMeshPaintEditorMode::InputDelta(FEditorViewportClient* InViewportClient, FViewport* InViewport, FVector& InDrag, FRotator& InRot, FVector& InScale)
{
	// Swallow viewport drag/orbit while actively painting with LMB!
	return bIsPainting;
}

bool UIsrionMeshPaintEditorMode::StartTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport)
{
	return bIsPainting;
}

bool UIsrionMeshPaintEditorMode::EndTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport)
{
	if (bIsPainting)
	{
		bIsPainting = false;
		bCloneAnchorSetForStroke = false;
		Canvas.EndStroke();
		if (InViewportClient)
		{
			InViewportClient->Invalidate();
		}
		return true;
	}
	return false;
}

bool UIsrionMeshPaintEditorMode::HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click)
{
	// Prevent Static/Skeletal Mesh Editor default selection clicks from stealing LMB while painting
	return (Click.GetKey() == EKeys::LeftMouseButton && !Click.IsAltDown());
}

bool UIsrionMeshPaintEditorMode::InputKey(FEditorViewportClient* ViewportClient, FViewport* Viewport, FKey Key, EInputEvent Event)
{
	if (!ViewportClient || !Viewport)
	{
		return false;
	}

	const bool bAltDown = Viewport->KeyState(EKeys::LeftAlt) || Viewport->KeyState(EKeys::RightAlt);
	const bool bCtrlDown = Viewport->KeyState(EKeys::LeftControl) || Viewport->KeyState(EKeys::RightControl);
	const bool bShiftDown = Viewport->KeyState(EKeys::LeftShift) || Viewport->KeyState(EKeys::RightShift);

	if (Event == IE_Pressed && bCtrlDown && !bAltDown)
	{
		if (Key == EKeys::Z)
		{
			if (bShiftDown ? Redo() : Undo()) { return true; }
		}
		else if (Key == EKeys::Y)
		{
			if (Redo()) { return true; }
		}
		else if (Key == EKeys::S)
		{
			FString Msg;
			SavePaintedTextures(Msg);
			return true;
		}
	}

	if (Event == IE_Pressed && !bAltDown && !bCtrlDown)
	{
		if (Key == EKeys::LeftBracket)
		{
			BrushSettings.BrushRadiusCm = FMath::Max(0.01f, BrushSettings.BrushRadiusCm * 0.85f);
			ViewportClient->Invalidate();
			return true;
		}
		if (Key == EKeys::RightBracket)
		{
			BrushSettings.BrushRadiusCm = FMath::Min(50.0f, BrushSettings.BrushRadiusCm * 1.18f);
			ViewportClient->Invalidate();
			return true;
		}
	}

	if (Key == EKeys::LeftMouseButton)
	{
		// Keep Alt+LMB free for standard UE camera orbit!
		if (bAltDown && !bIsPainting)
		{
			return false;
		}

		if (Event == IE_Pressed)
		{
			const int32 MX = Viewport->GetMouseX();
			const int32 MY = Viewport->GetMouseY();
			if (RaycastScreenPos(ViewportClient, MX, MY, HoverLocalPos, HoverLocalNorm, HoverUV, HoverTriIdx))
			{
				bHoverHitValid = true;
				HandlePrimaryPress(HoverLocalPos, HoverLocalNorm, HoverUV, HoverTriIdx, bShiftDown, bCtrlDown);
				// IMPORTANT: Never call Viewport->CaptureMouse(true) here — in Slate FSceneViewport::CaptureMouse(true)
				// activates UseHighPrecisionMouseMovement which locks the cursor in place and freezes MouseX/MouseY!
				ViewportClient->Invalidate();
				return true;
			}
		}
		else if (Event == IE_Released && bIsPainting)
		{
			bIsPainting = false;
			bCloneAnchorSetForStroke = false;
			Canvas.EndStroke();
			ViewportClient->Invalidate();
			return true;
		}
	}

	return Super::InputKey(ViewportClient, Viewport, Key, Event);
}

#undef LOCTEXT_NAMESPACE
