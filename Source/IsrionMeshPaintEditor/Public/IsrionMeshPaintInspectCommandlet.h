// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "IsrionMeshPaintInspectCommandlet.generated.h"

/**
 * Автотест плагина IsrionMeshPaint + вспомогательный реимпорт FBX в StaticMesh без потери материалов:
 * -run=IsrionMeshPaintInspect -StaticMesh="..." -SkeletalMesh="..." -HairMesh="..." [-DumpPreviewDir="..."]
 * -run=IsrionMeshPaintInspect -ReimportFBX="..." -TargetAsset="..."
 */
UCLASS()
class ISRIONMESHPAINTEDITOR_API UIsrionMeshPaintInspectCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UIsrionMeshPaintInspectCommandlet();
	virtual int32 Main(const FString& Params) override;
};
