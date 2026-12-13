// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Toolkits/BaseToolkit.h"
#include "IsrionMeshPaintDataTypes.h"

class UIsrionMeshPaintEditorMode;
class SUniformGridPanel;

class FIsrionMeshPaintEditorToolkit : public FModeToolkit
{
public:
	FIsrionMeshPaintEditorToolkit();
	virtual ~FIsrionMeshPaintEditorToolkit();

	virtual void Init(const TSharedPtr<IToolkitHost>& InitToolkitHost, TWeakObjectPtr<UEdMode> InOwningMode) override;
	virtual FName GetToolkitFName() const override { return FName("IsrionMeshPaintEditorToolkit"); }
	virtual FText GetBaseToolkitName() const override { return NSLOCTEXT("IsrionMeshPaint", "ToolkitName", "Isrion Mesh Paint"); }
	virtual TSharedPtr<SWidget> GetInlineContent() const override { return ToolkitWidget; }

	void RefreshSlotComboOptions();

private:
	TSharedRef<SWidget> BuildToolkitWidget();
	TSharedRef<SWidget> BuildMeshPaintTab();
	TSharedRef<SWidget> BuildHairStudioTab();
	TSharedRef<SWidget> MakeColorPickerButton(TFunction<FLinearColor()> Getter, TFunction<void(const FLinearColor&)> Setter, const FText& Label, const FText& Tip);

	UIsrionMeshPaintEditorMode* GetPaintMode() const;
	void RebuildSwatchGrid();

	TSharedPtr<SWidget> ToolkitWidget;
	TSharedPtr<SUniformGridPanel> SwatchGrid;
	TArray<TSharedPtr<FString>> SlotOptions;
	TArray<TSharedPtr<FString>> HairPresetOptions;
};
