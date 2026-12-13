// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Tools/LegacyEdModeWidgetHelpers.h"
#include "IsrionMeshPaintDataTypes.h"
#include "IsrionTextureCanvas.h"
#include "SceneView.h"
#include "IsrionMeshPaintEditorMode.generated.h"

class UStaticMesh;
class USkeletalMesh;
class UMeshComponent;
class UEditorViewportClient;

/**
 * Интерактивный режим покраски сетки и волос IsrionMeshPaint (работает как на StaticMesh, так и на SkeletalMesh).
 */
UCLASS()
class ISRIONMESHPAINTEDITOR_API UIsrionMeshPaintEditorMode : public UBaseLegacyWidgetEdMode
{
	GENERATED_BODY()

public:
	const static FEditorModeID ModeID;

	UIsrionMeshPaintEditorMode();

	// UEdMode interface
	virtual void Enter() override;
	virtual void Exit() override;
	virtual void CreateToolkit() override;
	virtual bool UsesToolkits() const override { return true; }

	// Viewport rendering & interactions
	virtual void Render(const FSceneView* View, FViewport* Viewport, FPrimitiveDrawInterface* PDI) override;
	virtual void DrawHUD(FEditorViewportClient* ViewportClient, FViewport* Viewport, const FSceneView* View, FCanvas* Canvas) override;
	virtual bool MouseMove(FEditorViewportClient* ViewportClient, FViewport* Viewport, int32 x, int32 y) override;
	virtual bool CapturedMouseMove(FEditorViewportClient* InViewportClient, FViewport* InViewport, int32 InMouseX, int32 InMouseY) override;
	virtual bool InputKey(FEditorViewportClient* ViewportClient, FViewport* Viewport, FKey Key, EInputEvent Event) override;
	virtual bool InputDelta(FEditorViewportClient* InViewportClient, FViewport* InViewport, FVector& InDrag, FRotator& InRot, FVector& InScale) override;
	virtual bool StartTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport) override;
	virtual bool EndTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport) override;
	virtual bool HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click) override;
	virtual bool ShouldDrawWidget() const override { return false; }
	virtual bool UsesTransformWidget() const override { return false; }
	virtual bool ShowModeWidgets() const override { return false; }
	virtual bool AllowsViewportDragTool() const override { return false; }
	virtual bool RequiresLegacyViewportInteractions() const override { return true; }

	// Mesh & Slot Setup
	void SetTargetStaticMesh(UStaticMesh* InStaticMesh, UMeshComponent* InPreviewComp = nullptr);
	void SetTargetSkeletalMesh(USkeletalMesh* InSkeletalMesh, UMeshComponent* InPreviewComp = nullptr);
	UObject* GetTargetMeshAsset() const;
	const TArray<FIsrionMaterialSlotTextures>& GetDiscoveredSlots() const { return DiscoveredSlots; }
	int32 GetActiveSlotIndex() const { return ActiveSlotIndex; }
	void SelectMaterialSlot(int32 SlotIdx);

	// Palette & Color Swatches
	void SetActiveColor(const FLinearColor& NewColor);
	const TArray<FLinearColor>& GetRecentColors() const { return RecentColors; }
	void AddColorToPalette(const FLinearColor& Color);
	const TArray<FLinearColor>& GetCustomPalette() const { return CustomPalette; }

	// Actions forwarded to Canvas
	bool CreateBackup(FString& OutMsg);
	bool RestoreFromBackup(FString& OutMsg);
	bool CreateWorkingCopy(FString& OutMsg);
	bool SavePaintedTextures(FString& OutMsg);
	bool FillActiveSlotNow(FString& OutMsg);
	bool HasBackupOnDisk() const;
	bool HasUncommittedChanges() const { return Canvas.HasUncommittedChanges(); }
	bool Undo();
	bool Redo();
	bool CanUndo() const { return Canvas.CanUndo(); }
	bool CanRedo() const { return Canvas.CanRedo(); }
	FString GetActiveToolHint() const;

	// Hair Studio actions
	void SelectHairPreset(EIsrionHairPreset NewPreset);
	bool ApplyHairStudio(FString& OutMsg);
	bool ResetHairToBackup(FString& OutMsg);
	bool UpgradeHairShader(FString& OutMsg);
	void ClearHairMask();
	void SetShowHairMaskOverlay(bool bShow);
	bool GetShowHairMaskOverlay() const { return Canvas.GetShowHairMaskOverlay(); }
	int32 GetHairMaskPixelCount() const { return Canvas.GetHairMaskPixelCount(); }

	void InvalidateAssociatedViewports();

public:
	UPROPERTY(EditAnywhere, Category = "Paint")
	EIsrionPaintTab ActiveTab = EIsrionPaintTab::MeshPaint;

	UPROPERTY(EditAnywhere, Category = "Paint")
	FIsrionMeshPaintBrushSettings BrushSettings;

	UPROPERTY(EditAnywhere, Category = "Hair")
	FIsrionHairStudioSettings HairSettings;

	FString StatusMessage;

protected:
	void RefreshSlotsAndLoad(int32 PreferredSlotIdx);
	void EnsurePreviewCompBound();
	bool RaycastScreenPos(FEditorViewportClient* ViewportClient, int32 X, int32 Y, FVector& OutLocalPos, FVector& OutLocalNorm, FVector2D& OutUV, int32& OutTriIdx) const;
	void HandlePrimaryPress(const FVector& LocalPos, const FVector& LocalNorm, const FVector2D& HitUV, int32 HitTriIdx, bool bShiftDown, bool bCtrlDown);
	void PaintStrokeTo(const FVector& TargetLocalPos, const FVector& TargetLocalNorm, bool bShiftDown);
	FTransform GetTargetWorldTransform() const;

	UPROPERTY(Transient)
	TWeakObjectPtr<UStaticMesh> TargetStaticMesh;

	UPROPERTY(Transient)
	TWeakObjectPtr<USkeletalMesh> TargetSkeletalMesh;

	UPROPERTY(Transient)
	TWeakObjectPtr<UMeshComponent> TargetPreviewComp;

	FIsrionPaintMeshCache MeshCache;
	FIsrionTextureCanvas Canvas;
	TArray<FIsrionMaterialSlotTextures> DiscoveredSlots;
	int32 ActiveSlotIndex = 0;

	TArray<FLinearColor> CustomPalette;
	TArray<FLinearColor> RecentColors;

	// Viewport interaction state
	bool bIsPainting = false;
	bool bHoverHitValid = false;
	FVector HoverLocalPos = FVector::ZeroVector;
	FVector HoverLocalNorm = FVector::UpVector;
	FVector2D HoverUV = FVector2D::ZeroVector;
	int32 HoverTriIdx = INDEX_NONE;
	FVector LastStrokeLocalPos = FVector::ZeroVector;

	// Clone stamp state
	bool bHasCloneSource = false;
	FVector CloneSourceLocalPos = FVector::ZeroVector;
	FVector CloneStrokeAnchorLocalPos = FVector::ZeroVector;
	bool bCloneAnchorSetForStroke = false;

	// Cached view projection for crisp raycast
	FViewMatrices LastViewMatrices;
	FIntRect LastViewRect;
	bool bHasLastView = false;
};
