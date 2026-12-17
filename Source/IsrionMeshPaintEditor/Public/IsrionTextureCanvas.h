// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IsrionMeshPaintDataTypes.h"
#include "UObject/StrongObjectPtr.h"

class UStaticMesh;
class USkeletalMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UMeshComponent;
class UTexture2D;

/** Треугольник кэша поверхности для быстрого 3D-рисования, клонирования и синтеза волос. */
struct FIsrionPaintTri
{
	FVector3f Pos[3];
	FVector3f Normal[3];
	FVector2f UV[3];
	FVector3f FaceNormal = FVector3f::UpVector;
	FVector2f FlowDirUV = FVector2f(0.0f, 1.0f); // направление сверху вниз (-Z) в UV
	float AvgNormZ = 0.5f;                       // 0 = кончики, 1 = макушка
	int32 MaterialIndex = 0;
	int32 UVIslandId = -1;
};

struct FIsrionPaintTriChunk
{
	FBox3f Bounds = FBox3f(ForceInit);
	TArray<int32> TriIndices;
};

/** Пространственный и топологический кэш StaticMesh / SkeletalMesh для кистей покраски. */
class ISRIONMESHPAINTEDITOR_API FIsrionPaintMeshCache
{
public:
	bool BuildFromStaticMesh(UStaticMesh* Mesh);
	bool BuildFromSkeletalMesh(USkeletalMesh* Mesh);
	void Reset();

	bool IsValid() const { return Triangles.Num() > 0; }
	const TArray<FIsrionPaintTri>& GetTriangles() const { return Triangles; }
	const FBox3f& GetBounds() const { return MeshBounds; }
	int32 GetMaterialSlotCount() const { return MaterialSlotCount; }

	/** Быстрый 3D-рейкаст по треугольникам меша (возвращает true при попадании). */
	bool RaycastMesh(
		const FVector& RayOrigin,
		const FVector& RayDir,
		int32 FilterMaterialSlot,
		FVector& OutHitPos,
		FVector& OutHitNormal,
		FVector2D& OutHitUV,
		int32& OutTriIndex) const;

	/** Возвращает индексы треугольников в сфере радиуса RadiusCm вокруг Center. */
	void GatherTrianglesInSphere(
		const FVector& Center,
		float RadiusCm,
		int32 FilterMaterialSlot,
		TArray<int32>& OutTriIndices) const;

private:
	void FinalizeTopologyAndChunks();

	TArray<FIsrionPaintTri> Triangles;
	TArray<FIsrionPaintTriChunk> Chunks;
	FBox3f MeshBounds = FBox3f(ForceInit);
	int32 MaterialSlotCount = 0;
};

/** Метаданные слота материала и найденных текстур (Tripo RM = R:AO, G:Roughness, B:Metallic). */
struct FIsrionMaterialSlotTextures
{
	int32 SlotIndex = 0;
	FName SlotName = NAME_None;
	TWeakObjectPtr<UMaterialInterface> Material;

	TWeakObjectPtr<UTexture2D> BaseColorTex;
	TWeakObjectPtr<UTexture2D> RMTex;
	TWeakObjectPtr<UTexture2D> RoughnessTex;
	TWeakObjectPtr<UTexture2D> MetallicTex;
	TWeakObjectPtr<UTexture2D> NormalTex;

	FName BaseColorParamName = NAME_None;
	FName RMParamName = NAME_None;
	FName RoughnessParamName = NAME_None;
	FName MetallicParamName = NAME_None;
	FName NormalParamName = NAME_None;
	bool bIsParametricMaterial = false;

	bool HasEditableTextures() const
	{
		return BaseColorTex.IsValid() || RMTex.IsValid() || RoughnessTex.IsValid() || NormalTex.IsValid();
	}

	bool IsEditable() const
	{
		return HasEditableTextures() || bIsParametricMaterial;
	}
};

/** Компактная запись Undo/Redo по изменённому прямоугольнику текстур. */
struct FIsrionPaintUndoStep
{
	FIntRect DirtyRect;
	TArray<FColor> OldBaseColor;
	TArray<FColor> NewBaseColor;
	TArray<FColor> OldRM;
	TArray<FColor> NewRM;
	TArray<FColor> OldNormal;
	TArray<FColor> NewNormal;
	bool bHasBaseColor = false;
	bool bHasRM = false;
	bool bHasNormal = false;
};

/**
 * Движок текстурного рисования и студии волос на 3D-сетке:
 * - Загружает BaseColor, RM (AO/Roughness/Metallic) и Normal в быстрые CPU-буферы
 * - Делает бэкап в 1 клик (дубликаты в PaintBackup/ + JSON-манифест) и откат к оригиналу
 * - Мгновенно обновляет GPU-регион (UpdateTextureRegions) во время мазка и сохраняет в UTexture2D::Source
 * - Поддерживает Brush, CloneStamp, SmudgeBlur, HealInpaint, FillUVIsland, FillColorWand, FillSlot, HairStudio
 */
class ISRIONMESHPAINTEDITOR_API FIsrionTextureCanvas
{
public:
	static void DiscoverMaterialSlots(UObject* MeshAsset, TArray<FIsrionMaterialSlotTextures>& OutSlots);

	bool LoadSlot(UObject* MeshAsset, const FIsrionMaterialSlotTextures& SlotInfo, FString& OutMessage);
	void Reset();

	bool IsLoaded() const { return HasTextureBuffers() || bParametricMode; }
	bool HasTextureBuffers() const { return Width > 0 && Height > 0 && BaseColorPixels.Num() == Width * Height; }
	bool IsParametricMode() const { return bParametricMode; }
	int32 GetWidth() const { return Width; }
	int32 GetHeight() const { return Height; }
	const FIsrionMaterialSlotTextures& GetSlotInfo() const { return CurrentSlot; }

	// --- Backup & Working Copy ---
	bool HasBackupOnDisk(UObject* MeshAsset) const;
	bool CreateBackup(UObject* MeshAsset, FString& OutMessage);
	bool RestoreFromBackup(UObject* MeshAsset, FString& OutMessage);
	bool CreateWorkingCopy(UObject* MeshAsset, int32 SlotIndex, FString& OutMessage);

	// --- Commit & Save ---
	bool CommitBuffersToSourceTextures(bool bSavePackages, FString& OutMessage);
	bool HasUncommittedChanges() const { return bHasUncommittedChanges; }

	// --- Live GPU Preview Material Override (Zero-crash uncompressed PF_B8G8R8A8) ---
	void AttachLivePreviewToComponent(UMeshComponent* PreviewComp, const TArray<FIsrionMaterialSlotTextures>& AllSlots);
	void DetachLivePreviewFromComponent(UMeshComponent* PreviewComp);
	void SetShowHairMaskOverlay(bool bShow);
	bool GetShowHairMaskOverlay() const { return bShowHairMaskOverlay; }
	UTexture2D* GetLiveBaseColorTex() const { return LiveBaseColorTex.Get(); }
	UTexture2D* GetLiveRMTex() const { return LiveRMTex.Get(); }
	UTexture2D* GetLiveNormalTex() const { return LiveNormalTex.Get(); }
	bool SharesBaseColorWithSlot(int32 SlotIdx) const { return SharedBaseColorSlots.Contains(SlotIdx); }

	// --- Undo / Redo ---
	void BeginStroke();
	void EndStroke();
	bool Undo();
	bool Redo();
	bool CanUndo() const { return UndoStack.Num() > 0; }
	bool CanRedo() const { return RedoStack.Num() > 0; }

	// --- 3D Painting & Sampling ---
	bool ApplyBrushStroke3D(
		const FIsrionPaintMeshCache& MeshCache,
		const FVector& HitPos,
		const FVector& HitNormal,
		const FVector& StrokeDelta3D,
		const FIsrionMeshPaintBrushSettings& Settings,
		bool bHasCloneSource,
		const FVector& CloneOffset3D,
		bool bEraseMask);

	bool SampleSurfaceAtHit(
		const FIsrionPaintMeshCache& MeshCache,
		const FVector2D& HitUV,
		FLinearColor& OutBaseColor,
		float& OutRoughness,
		float& OutMetallic,
		float& OutAO) const;

	bool FillUVIsland(const FIsrionPaintMeshCache& MeshCache, int32 HitTriIndex, const FIsrionMeshPaintBrushSettings& Settings);
	bool FillColorWand(const FIsrionPaintMeshCache& MeshCache, const FVector2D& HitUV, int32 HitTriIndex, const FIsrionMeshPaintBrushSettings& Settings);
	bool FillMaterialSlot(const FIsrionPaintMeshCache& MeshCache, const FIsrionMeshPaintBrushSettings& Settings);

	// --- Hair Studio ---
	int32 AutoDetectHairMaskByColor(const FIsrionPaintMeshCache& MeshCache, const FVector2D& SeedUV, float ColorTolerance);
	void ClearHairMask();
	int32 GetHairMaskPixelCount() const;
	bool ApplyHairStudioEffect(const FIsrionPaintMeshCache& MeshCache, const FIsrionHairStudioSettings& Settings, FString& OutMessage);
	bool ResetHairToBackup(FString& OutMessage);
	UMaterialInterface* UpgradeToRealisticHairMaterial(UObject* MeshAsset, int32 SlotIndex, FString& OutMessage);

	// --- Diagnostics & Preview ---
	const TArray<FColor>& GetBaseColorBuffer() const { return BaseColorPixels; }
	const TArray<FColor>& GetRMBuffer() const { return RMPixels; }
	const TArray<FColor>& GetNormalBuffer() const { return NormalPixels; }
	const TArray<uint8>& GetHairMaskBuffer() const { return HairMask; }
	bool SaveDebugPreviewPNG(const FString& FilePath, int32 ChannelIndex = 0) const; // 0=BaseColor, 1=RM, 2=Normal

private:
	bool ReadTextureToBuffer(UTexture2D* Tex, int32 TargetW, int32 TargetH, bool bExpectSRGB, TArray<FColor>& OutPixels);
	bool WriteBufferToTextureSource(UTexture2D* Tex, const TArray<FColor>& Pixels, bool bIsSRGB);
	void CreateLivePreviewTextures();
	void DestroyLivePreviewTextures();
	void BindLiveNormalOnActiveMIDs();
	static UMaterial* GetOrCreatePreviewMasterMaterial();
	void PushDirtyRectToGPU(const FIntRect& Rect);
	void PushFullBuffersToGPU();
	void ExpandDirtyRect(FIntRect& Rect, int32 X, int32 Y) const;
	static UTexture2D* DuplicateTextureAsset(UTexture2D* SourceTex, const FString& DestPkgPath, const FString& DestName);
	static UMaterialInterface* DuplicateAndRebindMaterial(
		UMaterialInterface* SourceMat,
		const FString& DestPkgPath,
		const FString& DestName,
		const FIsrionMaterialSlotTextures& OldSlot,
		UTexture2D* NewBC,
		UTexture2D* NewRM,
		UTexture2D* NewNorm);
	static void RebindMaterialTextures(
		UMaterialInterface* Mat,
		const FIsrionMaterialSlotTextures& OldSlot,
		UTexture2D* NewBC,
		UTexture2D* NewRM,
		UTexture2D* NewNorm);

	FIsrionMaterialSlotTextures CurrentSlot;
	int32 Width = 0;
	int32 Height = 0;

	TArray<FColor> BaseColorPixels;
	TArray<FColor> RMPixels;     // R = AO, G = Roughness, B = Metallic, A = 255
	TArray<FColor> NormalPixels; // Linear Tangent Normal

	TArray<FColor> BackupBaseColor;
	TArray<FColor> BackupRM;
	TArray<FColor> BackupNormal;
	TArray<uint8> HairMask;      // 0..255 mask for shared body atlas

	// Live transient uncompressed GPU textures & preview MIDs (supports multiple slots sharing one atlas!)
	TStrongObjectPtr<UTexture2D> LiveBaseColorTex;
	TStrongObjectPtr<UTexture2D> LiveRMTex;
	TStrongObjectPtr<UTexture2D> LiveNormalTex;
	TArray<TStrongObjectPtr<UMaterialInstanceDynamic>> LivePreviewMIDs;
	TArray<int32> AttachedSlotIndices;
	TArray<FName> AttachedNormalParamNames;
	TSet<int32> SharedBaseColorSlots;
	TWeakObjectPtr<UMeshComponent> AttachedPreviewComp;
	bool bLiveNormalBound = false;
	bool bHasUncommittedChanges = false;
	bool bShowHairMaskOverlay = false;

	// Parametric Hair-Card MaterialInstance mode (e.g. M_MedievalHair_Master with RootColor/TipColor/HairRoughness & protected AlphaMask)
	bool bParametricMode = false;
	TMap<FName, FLinearColor> BackupVectorParams;
	TMap<FName, float> BackupScalarParams;
	TMap<FName, FLinearColor> CurrentVectorParams;
	TMap<FName, float> CurrentScalarParams;

	// Stroke / Undo tracking
	bool bStrokeActive = false;
	FIntRect StrokeDirtyRect;
	TArray<FColor> StrokePreBaseColor;
	TArray<FColor> StrokePreRM;
	TArray<FColor> StrokePreNormal;
	TArray<FIsrionPaintUndoStep> UndoStack;
	TArray<FIsrionPaintUndoStep> RedoStack;
	static constexpr int32 MaxUndoSteps = 20;
};
