// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#include "IsrionMeshPaintEditorToolkit.h"
#include "IsrionMeshPaintEditorMode.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Colors/SColorPicker.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "FIsrionMeshPaintEditorToolkit"

FIsrionMeshPaintEditorToolkit::FIsrionMeshPaintEditorToolkit() = default;
FIsrionMeshPaintEditorToolkit::~FIsrionMeshPaintEditorToolkit() = default;

UIsrionMeshPaintEditorMode* FIsrionMeshPaintEditorToolkit::GetPaintMode() const
{
	return Cast<UIsrionMeshPaintEditorMode>(GetScriptableEditorMode().Get());
}

void FIsrionMeshPaintEditorToolkit::Init(const TSharedPtr<IToolkitHost>& InitToolkitHost, TWeakObjectPtr<UEdMode> InOwningMode)
{
	FModeToolkit::Init(InitToolkitHost, InOwningMode);

	HairPresetOptions = {
		MakeShared<FString>(TEXT("Угольно-чёрный (без синевы)")),
		MakeShared<FString>(TEXT("Вороное крыло (с синим отливом)")),
		MakeShared<FString>(TEXT("Горький эспрессо")),
		MakeShared<FString>(TEXT("Тёплый каштан")),
		MakeShared<FString>(TEXT("Медно-рыжий")),
		MakeShared<FString>(TEXT("Медовый блонд")),
		MakeShared<FString>(TEXT("Пепельный блонд")),
		MakeShared<FString>(TEXT("Серебристый седой")),
		MakeShared<FString>(TEXT("Свой цвет"))
	};

	RefreshSlotComboOptions();
	ToolkitWidget = BuildToolkitWidget();
	RebuildSwatchGrid();
}

void FIsrionMeshPaintEditorToolkit::RefreshSlotComboOptions()
{
	SlotOptions.Reset();
	if (UIsrionMeshPaintEditorMode* Mode = GetPaintMode())
	{
		for (const FIsrionMaterialSlotTextures& Slot : Mode->GetDiscoveredSlots())
		{
			SlotOptions.Add(MakeShared<FString>(FString::Printf(TEXT("[%d] %s"), Slot.SlotIndex, *Slot.SlotName.ToString())));
		}
	}
	if (SlotOptions.Num() == 0)
	{
		SlotOptions.Add(MakeShared<FString>(TEXT("[0] По умолчанию")));
	}
}

void FIsrionMeshPaintEditorToolkit::RebuildSwatchGrid()
{
	if (!SwatchGrid.IsValid())
	{
		return;
	}
	SwatchGrid->ClearChildren();
	UIsrionMeshPaintEditorMode* Mode = GetPaintMode();
	if (!Mode)
	{
		return;
	}

	const TArray<FLinearColor>& Swatches = Mode->GetCustomPalette();
	for (int32 i = 0; i < Swatches.Num(); ++i)
	{
		const FLinearColor Col = Swatches[i];
		SwatchGrid->AddSlot(i % 6, i / 6)
		[
			SNew(SBox).WidthOverride(26.0f).HeightOverride(22.0f).Padding(1.0f)
			[
				SNew(SColorBlock)
				.Color(Col)
				.ShowBackgroundForAlpha(false)
				.OnMouseButtonDown_Lambda([this, Col](const FGeometry&, const FPointerEvent& MouseEvent) -> FReply
				{
					if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
					{
						if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
						{
							M->SetActiveColor(Col);
						}
						return FReply::Handled();
					}
					return FReply::Unhandled();
				})
			]
		];
	}
}

TSharedRef<SWidget> FIsrionMeshPaintEditorToolkit::MakeColorPickerButton(
	TFunction<FLinearColor()> Getter,
	TFunction<void(const FLinearColor&)> Setter,
	const FText& Label,
	const FText& Tip)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(Label).ToolTipText(Tip)
		]
		+ SHorizontalBox::Slot().FillWidth(0.45f)
		[
			SNew(SBox).HeightOverride(24.0f)
			[
				SNew(SColorBlock)
				.Color_Lambda([Getter]() { return Getter(); })
				.ShowBackgroundForAlpha(false)
				.ToolTipText(Tip)
				.OnMouseButtonDown_Lambda([Getter, Setter](const FGeometry&, const FPointerEvent& Event) -> FReply
				{
					if (Event.GetEffectingButton() == EKeys::LeftMouseButton)
					{
						FColorPickerArgs Args;
						Args.InitialColor = Getter();
						Args.bUseAlpha = false;
						Args.bIsModal = false;
						Args.OnColorCommitted = FOnLinearColorValueChanged::CreateLambda([Setter](FLinearColor NewCol)
						{
							Setter(NewCol);
						});
						OpenColorPicker(Args);
						return FReply::Handled();
					}
					return FReply::Unhandled();
				})
			]
		];
}

TSharedRef<SWidget> FIsrionMeshPaintEditorToolkit::BuildToolkitWidget()
{
	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(8.0f)
		[
			SNew(SVerticalBox)

			// Header & Active Mesh
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					UIsrionMeshPaintEditorMode* Mode = GetPaintMode();
					UObject* Asset = Mode ? Mode->GetTargetMeshAsset() : nullptr;
					return FText::FromString(Asset
						? FString::Printf(TEXT("Isrion Mesh Paint — %s"), *Asset->GetName())
						: TEXT("Isrion Mesh Paint"));
				})
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
			]

			// Material Slot Selector
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.35f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("MatSlotLbl", "Слот:"))
					.ToolTipText(LOCTEXT("MatSlotTip", "Слот материала сетки, чьи текстуры сейчас редактируются."))
				]
				+ SHorizontalBox::Slot().FillWidth(0.65f)
				[
					SNew(SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&SlotOptions)
					.OnComboBoxOpening_Lambda([this]() { RefreshSlotComboOptions(); })
					.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item) { return SNew(STextBlock).Text(FText::FromString(*Item)); })
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> NewSel, ESelectInfo::Type)
					{
						const int32 Idx = SlotOptions.IndexOfByKey(NewSel);
						if (Idx != INDEX_NONE)
						{
							if (UIsrionMeshPaintEditorMode* Mode = GetPaintMode())
							{
								Mode->SelectMaterialSlot(Idx);
							}
						}
					})
					[
						SNew(STextBlock).Text_Lambda([this]()
						{
							UIsrionMeshPaintEditorMode* Mode = GetPaintMode();
							const int32 Idx = Mode ? Mode->GetActiveSlotIndex() : 0;
							return SlotOptions.IsValidIndex(Idx) ? FText::FromString(*SlotOptions[Idx]) : FText::FromString(TEXT("[0]"));
						})
					]
				]
			]

			// Backup / Restore / Working Copy / Save Row
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 2.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(0.0f, 0.0f, 2.0f, 0.0f)
				[
					SNew(SButton).HAlign(HAlign_Center)
					.ToolTipText(LOCTEXT("BackupTip", "Сохраняет резервную копию исходных текстур и материала в папку PaintBackup/."))
					.OnClicked_Lambda([this]() -> FReply
					{
						if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { FString Msg; M->CreateBackup(Msg); }
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Text(LOCTEXT("BackupBtn", "Бэкап оригинала"))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(2.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SButton).HAlign(HAlign_Center)
					.ToolTipText(LOCTEXT("RestoreTip", "Восстанавливает исходные текстуры и материал из последнего бэкапа."))
					.OnClicked_Lambda([this]() -> FReply
					{
						if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { FString Msg; M->RestoreFromBackup(Msg); }
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Text(LOCTEXT("RestoreBtn", "Откат к бэкапу"))
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 4.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(0.0f, 0.0f, 2.0f, 0.0f)
				[
					SNew(SButton).HAlign(HAlign_Center)
					.ToolTipText(LOCTEXT("WorkCopyTip", "Создаёт дубликат текстур и материала в PaintedTextures/, чтобы не менять оригинал Tripo."))
					.OnClicked_Lambda([this]() -> FReply
					{
						if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { FString Msg; M->CreateWorkingCopy(Msg); }
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Text(LOCTEXT("WorkCopyBtn", "Рабочая копия"))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(2.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SButton).HAlign(HAlign_Center)
					.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.ToolTipText(LOCTEXT("SaveTexTip", "Записывает нарисованные изменения в UTexture2D и сохраняет ассеты на диск (Ctrl+S)."))
					.OnClicked_Lambda([this]() -> FReply
					{
						if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { FString Msg; M->SavePaintedTextures(Msg); }
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Text(LOCTEXT("SaveTexBtn", "Сохранить (Ctrl+S)"))
					]
				]
			]

			// Undo / Redo
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 6.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(0.0f, 0.0f, 2.0f, 0.0f)
				[
					SNew(SButton).HAlign(HAlign_Center)
					.IsEnabled_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M && M->CanUndo(); })
					.OnClicked_Lambda([this]() -> FReply { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->Undo(); } return FReply::Handled(); })
					[
						SNew(STextBlock).Text(LOCTEXT("UndoBtn", "Отмена (Ctrl+Z)"))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(2.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SButton).HAlign(HAlign_Center)
					.IsEnabled_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M && M->CanRedo(); })
					.OnClicked_Lambda([this]() -> FReply { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->Redo(); } return FReply::Handled(); })
					[
						SNew(STextBlock).Text(LOCTEXT("RedoBtn", "Повтор (Ctrl+Y)"))
					]
				]
			]

			// 2 Main Tabs Switcher: Кисть и PBR | Волосы
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 6.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(0.0f, 0.0f, 2.0f, 0.0f)
				[
					SNew(SBorder)
					.Padding(2.0f)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([this]()
					{
						UIsrionMeshPaintEditorMode* M = GetPaintMode();
						const bool bOn = !M || M->ActiveTab == EIsrionPaintTab::MeshPaint;
						return bOn ? FLinearColor(0.12f, 0.48f, 0.95f, 1.0f) : FLinearColor(0.12f, 0.12f, 0.12f, 0.6f);
					})
					[
						SNew(SButton).HAlign(HAlign_Center)
						.OnClicked_Lambda([this]() -> FReply
						{
							if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
							{
								M->ActiveTab = EIsrionPaintTab::MeshPaint;
								if (M->BrushSettings.ActiveTool == EIsrionPaintTool::HairStrandBrush
									|| M->BrushSettings.ActiveTool == EIsrionPaintTool::HairMaskBrush
									|| M->BrushSettings.ActiveTool == EIsrionPaintTool::HairAutoMask)
								{
									M->BrushSettings.ActiveTool = EIsrionPaintTool::Brush;
								}
								M->SetShowHairMaskOverlay(false);
							}
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Font_Lambda([this]()
							{
								UIsrionMeshPaintEditorMode* M = GetPaintMode();
								const bool bOn = !M || M->ActiveTab == EIsrionPaintTab::MeshPaint;
								return FCoreStyle::GetDefaultFontStyle(bOn ? "Bold" : "Regular", 10);
							})
							.Text(LOCTEXT("TabMeshPaint", "Кисть и PBR"))
						]
					]
				]
				+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(2.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SBorder)
					.Padding(2.0f)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([this]()
					{
						UIsrionMeshPaintEditorMode* M = GetPaintMode();
						const bool bOn = M && M->ActiveTab == EIsrionPaintTab::HairStudio;
						return bOn ? FLinearColor(0.12f, 0.48f, 0.95f, 1.0f) : FLinearColor(0.12f, 0.12f, 0.12f, 0.6f);
					})
					[
						SNew(SButton).HAlign(HAlign_Center)
						.OnClicked_Lambda([this]() -> FReply
						{
							if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
							{
								M->ActiveTab = EIsrionPaintTab::HairStudio;
							}
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Font_Lambda([this]()
							{
								UIsrionMeshPaintEditorMode* M = GetPaintMode();
								const bool bOn = M && M->ActiveTab == EIsrionPaintTab::HairStudio;
								return FCoreStyle::GetDefaultFontStyle(bOn ? "Bold" : "Regular", 10);
							})
							.Text(LOCTEXT("TabHairStudio", "Волосы"))
						]
					]
				]
			]

			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SWidgetSwitcher)
				.WidgetIndex_Lambda([this]()
				{
					UIsrionMeshPaintEditorMode* M = GetPaintMode();
					return (M && M->ActiveTab == EIsrionPaintTab::HairStudio) ? 1 : 0;
				})
				+ SWidgetSwitcher::Slot() [ BuildMeshPaintTab() ]
				+ SWidgetSwitcher::Slot() [ BuildHairStudioTab() ]
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f) [ SNew(SSeparator) ]

			// Status Bar
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder).Padding(6.0f)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Text_Lambda([this]()
					{
						UIsrionMeshPaintEditorMode* M = GetPaintMode();
						return FText::FromString(M ? M->StatusMessage : TEXT(""));
					})
				]
			]
		];
}

TSharedRef<SWidget> FIsrionMeshPaintEditorToolkit::BuildMeshPaintTab()
{
	auto MakeToolBtn = [this](EIsrionPaintTool Tool, const FText& Label, const FText& Tip) -> TSharedRef<SWidget>
	{
		return SNew(SBorder)
			.Padding(2.0f)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor_Lambda([this, Tool]()
			{
				UIsrionMeshPaintEditorMode* M = GetPaintMode();
				const bool bActive = M && M->BrushSettings.ActiveTool == Tool;
				return bActive ? FLinearColor(0.14f, 0.55f, 1.0f, 1.0f) : FLinearColor(0.08f, 0.08f, 0.08f, 0.5f);
			})
			[
				SNew(SButton)
				.HAlign(HAlign_Center)
				.ToolTipText(Tip)
				.OnClicked_Lambda([this, Tool]() -> FReply
				{
					if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
					{
						M->BrushSettings.ActiveTool = Tool;
						M->StatusMessage = M->GetActiveToolHint();
						M->InvalidateAssociatedViewports();
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font_Lambda([this, Tool]()
					{
						UIsrionMeshPaintEditorMode* M = GetPaintMode();
						const bool bActive = M && M->BrushSettings.ActiveTool == Tool;
						return FCoreStyle::GetDefaultFontStyle(bActive ? "Bold" : "Regular", 9);
					})
					.Text(Label)
				]
			];
	};

	TSharedRef<SUniformGridPanel> ToolGrid = SNew(SUniformGridPanel).SlotPadding(FMargin(2.0f));
	ToolGrid->AddSlot(0, 0) [ MakeToolBtn(EIsrionPaintTool::Brush,            LOCTEXT("TBrush", "Кисть"),        LOCTEXT("TBrushTip", "Рисование цветом и PBR по поверхности (зажать ЛКМ и вести).")) ];
	ToolGrid->AddSlot(1, 0) [ MakeToolBtn(EIsrionPaintTool::CloneStamp,       LOCTEXT("TClone", "Штамп"),        LOCTEXT("TCloneTip", "Клон-штамп: копирует текстуру с чистого места (Ctrl+ЛКМ — задать образец, ЛКМ — рисовать поверх дефекта).")) ];
	ToolGrid->AddSlot(2, 0) [ MakeToolBtn(EIsrionPaintTool::HealInpaint,      LOCTEXT("THeal",  "Лечить"),       LOCTEXT("THealTip",  "Автоматически затягивает пятна доминирующим цветом вокруг и разглаживает чёрные швы Normal Map от волос Tripo.")) ];
	ToolGrid->AddSlot(0, 1) [ MakeToolBtn(EIsrionPaintTool::SmudgeBlur,       LOCTEXT("TSmudge","Смягчить"),     LOCTEXT("TSmudgeTip","Плавно размывает резкие стыки цвета и смягчает рельефные полосы в Normal Map.")) ];
	ToolGrid->AddSlot(1, 1) [ MakeToolBtn(EIsrionPaintTool::Eyedropper,       LOCTEXT("TPick",  "Пипетка"),      LOCTEXT("TPickTip",  "Снимает цвет и PBR с поверхности (или Shift+ЛКМ).")) ];
	ToolGrid->AddSlot(2, 1) [ MakeToolBtn(EIsrionPaintTool::EraseToBackup,    LOCTEXT("TErase", "Ластик"),       LOCTEXT("TEraseTip", "Возвращает область к исходному бэкапу.")) ];
	ToolGrid->AddSlot(0, 2) [ MakeToolBtn(EIsrionPaintTool::FillUVIsland,     LOCTEXT("TFillUV","Залить UV"),    LOCTEXT("TFillUVTip","Кликните по сегменту сетки, чтобы залить его UV-остров.")) ];
	ToolGrid->AddSlot(1, 2) [ MakeToolBtn(EIsrionPaintTool::FillColorWand,    LOCTEXT("TFillCW","По цвету"),     LOCTEXT("TFillCWTip","Кликните по цвету на сетке — зальёт связную область схожего оттенка.")) ];
	ToolGrid->AddSlot(2, 2)
	[
		SNew(SBorder).Padding(2.0f).BorderImage(FAppStyle::GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.25f, 0.25f, 0.25f, 0.7f))
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.ToolTipText(LOCTEXT("TFillSlTip", "Мгновенно заливает весь активный слот материала выбранным цветом/PBR."))
			.OnClicked_Lambda([this]() -> FReply
			{
				if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
				{
					FString Msg;
					M->FillActiveSlotNow(Msg);
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
				.Text(LOCTEXT("TFillSl", "Весь слот!"))
			]
		]
	];

	// Dedicated 2-button Face / Skin Detail row: Веснушки + Румяна
	TSharedRef<SHorizontalBox> MakeupRow = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(2.0f, 0.0f)
		[
			MakeToolBtn(EIsrionPaintTool::Freckles, LOCTEXT("TFreck", "Веснушки"), LOCTEXT("TFreckTip", "Натуральная кисть веснушек: органично рассыпает точки разного размера и теплоты по носу и щекам."))
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(2.0f, 0.0f)
		[
			MakeToolBtn(EIsrionPaintTool::Blush, LOCTEXT("TBlush", "Румяна"), LOCTEXT("TBlushTip", "Косметическая аэрограф-кисть для мягкого естественного румянца на щеках и носу."))
		];

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f) [ ToolGrid ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f) [ MakeupRow ]

		// Active tool quick hint
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 2.0f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Font(FCoreStyle::GetDefaultFontStyle("Italic", 8))
			.ColorAndOpacity(FSlateColor(FLinearColor(0.75f, 0.88f, 1.0f)))
			.Text_Lambda([this]()
			{
				UIsrionMeshPaintEditorMode* M = GetPaintMode();
				return FText::FromString(M ? M->GetActiveToolHint() : TEXT(""));
			})
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f) [ SNew(SSeparator) ]

		// Brush Parameters
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("RadLbl", "Радиус (см) [/]")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.01f).MaxValue(50.0f).MinSliderValue(0.01f).MaxSliderValue(15.0f).SliderExponent(3.0f).Delta(0.01f).MaxFractionalDigits(2).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.BrushRadiusCm : 3.5f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BrushRadiusCm = FMath::Clamp(V, 0.01f, 50.0f); M->InvalidateAssociatedViewports(); } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BrushRadiusCm = FMath::Clamp(V, 0.01f, 50.0f); M->InvalidateAssociatedViewports(); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("StrLbl", "Сила кисти")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.02f).MaxValue(1.0f).MinSliderValue(0.05f).MaxSliderValue(1.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.BrushStrength : 0.78f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BrushStrength = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BrushStrength = FMath::Clamp(V, 0.02f, 1.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("FallLbl", "Мягкость края")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.0f).MaxValue(1.0f).MinSliderValue(0.0f).MaxSliderValue(1.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.BrushFalloff : 0.45f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BrushFalloff = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BrushFalloff = FMath::Clamp(V, 0.0f, 1.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("TolLbl", "Допуск заливки по цвету")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.02f).MaxValue(0.60f).MinSliderValue(0.02f).MaxSliderValue(0.50f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.ColorWandTolerance : 0.14f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.ColorWandTolerance = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.ColorWandTolerance = FMath::Clamp(V, 0.02f, 0.60f); } })
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.5f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (M && M->BrushSettings.bSurfaceNormalCheck) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.bSurfaceNormalCheck = (S == ECheckBoxState::Checked); } })
				[
					SNew(STextBlock).Text(LOCTEXT("SurfChk", "Передний слой"))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(0.5f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (M && M->BrushSettings.bMirrorSymmetryX) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.bMirrorSymmetryX = (S == ECheckBoxState::Checked); } })
				[
					SNew(STextBlock).Text(LOCTEXT("SymChk", "Симметрия X"))
				]
			]
		]

		// Dedicated Freckles Panel (auto-shown when Freckles tool is active)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.Padding(6.0f)
			.Visibility_Lambda([this]()
			{
				UIsrionMeshPaintEditorMode* M = GetPaintMode();
				return (M && M->BrushSettings.ActiveTool == EIsrionPaintTool::Freckles) ? EVisibility::Visible : EVisibility::Collapsed;
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("FreckHdr", "Настройки веснушек"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
					.ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.78f, 0.45f)))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
				[
					MakeColorPickerButton(
						[this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.FreckleColor : FLinearColor(0.24f, 0.11f, 0.055f, 1.0f); },
						[this](const FLinearColor& C) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.FreckleColor = C; } },
						LOCTEXT("FreckColLbl", "Цвет веснушек"),
						LOCTEXT("FreckColTip", "Базовый оттенок веснушек (автоматически мягко смешивается с кожей и варьируется по яркости).")
					)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 2.0f, 0.0f)
					[
						SNew(SButton).HAlign(HAlign_Center)
						.ToolTipText(LOCTEXT("FreckPre1Tip", "Лёгкие золотисто-рыжие солнечные веснушки."))
						.OnClicked_Lambda([this]() -> FReply
						{
							if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.FreckleColor = FLinearColor(0.38f, 0.19f, 0.09f, 1.0f); }
							return FReply::Handled();
						})
						[ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8)).Text(LOCTEXT("FreckPre1", "Светлые")) ]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(2.0f, 0.0f)
					[
						SNew(SButton).HAlign(HAlign_Center)
						.ToolTipText(LOCTEXT("FreckPre2Tip", "Натуральные тёплые рыже-коричневые веснушки (как у Люсии)."))
						.OnClicked_Lambda([this]() -> FReply
						{
							if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.FreckleColor = FLinearColor(0.24f, 0.11f, 0.055f, 1.0f); }
							return FReply::Handled();
						})
						[ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8)).Text(LOCTEXT("FreckPre2", "Тёплые")) ]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(2.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SButton).HAlign(HAlign_Center)
						.ToolTipText(LOCTEXT("FreckPre3Tip", "Выразительные тёмно-коричневые веснушки."))
						.OnClicked_Lambda([this]() -> FReply
						{
							if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.FreckleColor = FLinearColor(0.12f, 0.055f, 0.030f, 1.0f); }
							return FReply::Handled();
						})
						[ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8)).Text(LOCTEXT("FreckPre3", "Тёмные")) ]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("FreckDenLbl", "Плотность")) ]
					+ SHorizontalBox::Slot().FillWidth(0.45f)
					[
						SNew(SNumericEntryBox<float>).MinValue(0.10f).MaxValue(1.0f).MinSliderValue(0.10f).MaxSliderValue(1.0f).Delta(0.05f).MaxFractionalDigits(2).AllowSpin(true)
						.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.FreckleDensity : 0.55f; })
						.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.FreckleDensity = FMath::Clamp(V, 0.10f, 1.0f); } })
						.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.FreckleDensity = FMath::Clamp(V, 0.10f, 1.0f); } })
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("FreckSzLbl", "Размер (см)")) ]
					+ SHorizontalBox::Slot().FillWidth(0.45f)
					[
						SNew(SNumericEntryBox<float>).MinValue(0.02f).MaxValue(0.35f).MinSliderValue(0.03f).MaxSliderValue(0.25f).Delta(0.01f).MaxFractionalDigits(2).AllowSpin(true)
						.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.FreckleSizeCm : 0.085f; })
						.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.FreckleSizeCm = FMath::Clamp(V, 0.02f, 0.35f); } })
						.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.FreckleSizeCm = FMath::Clamp(V, 0.02f, 0.35f); } })
					]
				]
			]
		]

		// Dedicated Blush Panel (auto-shown when Blush tool is active)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.Padding(6.0f)
			.Visibility_Lambda([this]()
			{
				UIsrionMeshPaintEditorMode* M = GetPaintMode();
				return (M && M->BrushSettings.ActiveTool == EIsrionPaintTool::Blush) ? EVisibility::Visible : EVisibility::Collapsed;
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("BlushHdr", "Настройки румян"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
					.ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.56f, 0.66f)))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
				[
					MakeColorPickerButton(
						[this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.BlushColor : FLinearColor(0.84f, 0.34f, 0.26f, 1.0f); },
						[this](const FLinearColor& C) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BlushColor = C; } },
						LOCTEXT("BlushColLbl", "Цвет румян"),
						LOCTEXT("BlushColTip", "Косметический оттенок румян — мягко ложится поверх кожи и не закрашивает веснушки.")
					)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 2.0f, 0.0f)
					[
						SNew(SButton).HAlign(HAlign_Center)
						.ToolTipText(LOCTEXT("BlushPre1Tip", "Тёплый натуральный персиково-розовый румянец."))
						.OnClicked_Lambda([this]() -> FReply
						{
							if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BlushColor = FLinearColor(0.84f, 0.34f, 0.26f, 1.0f); }
							return FReply::Handled();
						})
						[ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8)).Text(LOCTEXT("BlushPre1", "Персик")) ]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f, 0.0f)
					[
						SNew(SButton).HAlign(HAlign_Center)
						.ToolTipText(LOCTEXT("BlushPre2Tip", "Нежный свежий розовый румянец."))
						.OnClicked_Lambda([this]() -> FReply
						{
							if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BlushColor = FLinearColor(0.80f, 0.24f, 0.34f, 1.0f); }
							return FReply::Handled();
						})
						[ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8)).Text(LOCTEXT("BlushPre2", "Розовый")) ]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(1.0f, 0.0f)
					[
						SNew(SButton).HAlign(HAlign_Center)
						.ToolTipText(LOCTEXT("BlushPre3Tip", "Тёплый солнечный коралловый румянец."))
						.OnClicked_Lambda([this]() -> FReply
						{
							if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BlushColor = FLinearColor(0.88f, 0.28f, 0.22f, 1.0f); }
							return FReply::Handled();
						})
						[ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8)).Text(LOCTEXT("BlushPre3", "Коралл")) ]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(2.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SButton).HAlign(HAlign_Center)
						.ToolTipText(LOCTEXT("BlushPre4Tip", "Глубокий морозный ягодный румянец."))
						.OnClicked_Lambda([this]() -> FReply
						{
							if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BlushColor = FLinearColor(0.58f, 0.14f, 0.24f, 1.0f); }
							return FReply::Handled();
						})
						[ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8)).Text(LOCTEXT("BlushPre4", "Ягода")) ]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("BlushSoftLbl", "Мягкость растушёвки")) ]
					+ SHorizontalBox::Slot().FillWidth(0.45f)
					[
						SNew(SNumericEntryBox<float>).MinValue(0.20f).MaxValue(1.0f).MinSliderValue(0.20f).MaxSliderValue(1.0f).Delta(0.05f).MaxFractionalDigits(2).AllowSpin(true)
						.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.BlushSoftness : 0.78f; })
						.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BlushSoftness = FMath::Clamp(V, 0.20f, 1.0f); } })
						.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.BlushSoftness = FMath::Clamp(V, 0.20f, 1.0f); } })
					]
				]
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f) [ SNew(SSeparator) ]

		// Color Picker & Swatch Palette
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			MakeColorPickerButton(
				[this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.PaintColor : FLinearColor::White; },
				[this](const FLinearColor& C) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->SetActiveColor(C); } },
				LOCTEXT("MainColLbl", "Цвет кисти (BaseColor)"),
				LOCTEXT("MainColTip", "Нажмите на цветной блок, чтобы открыть полную палитру цветов UE.")
			)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.65f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(LOCTEXT("PalLbl", "Палитра оттенков:"))
			]
			+ SHorizontalBox::Slot().FillWidth(0.35f)
			[
				SNew(SButton).HAlign(HAlign_Center)
				.ToolTipText(LOCTEXT("AddPalTip", "Добавляет текущий цвет кисти в палитру."))
				.OnClicked_Lambda([this]() -> FReply
				{
					if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
					{
						M->AddColorToPalette(M->BrushSettings.PaintColor);
						RebuildSwatchGrid();
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("AddPalBtn", "+ В палитру"))
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SAssignNew(SwatchGrid, SUniformGridPanel)
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f) [ SNew(SSeparator) ]

		// PBR Channels
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(STextBlock).Text(LOCTEXT("PBRHdr", "PBR-каналы кисти")).Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SCheckBox)
			.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (M && M->BrushSettings.bPaintBaseColor) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.bPaintBaseColor = (S == ECheckBoxState::Checked); } })
			[
				SNew(STextBlock).Text(LOCTEXT("ChkBC", "Красить BaseColor (цвет)"))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (M && M->BrushSettings.bPaintRoughness) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.bPaintRoughness = (S == ECheckBoxState::Checked); } })
				[
					SNew(STextBlock).Text(LOCTEXT("ChkRough", "Roughness"))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.0f).MaxValue(1.0f).MinSliderValue(0.0f).MaxSliderValue(1.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.TargetRoughness : 0.55f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.TargetRoughness = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.TargetRoughness = FMath::Clamp(V, 0.0f, 1.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (M && M->BrushSettings.bPaintMetallic) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.bPaintMetallic = (S == ECheckBoxState::Checked); } })
				[
					SNew(STextBlock).Text(LOCTEXT("ChkMet", "Metallic"))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.0f).MaxValue(1.0f).MinSliderValue(0.0f).MaxSliderValue(1.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.TargetMetallic : 0.0f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.TargetMetallic = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.TargetMetallic = FMath::Clamp(V, 0.0f, 1.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (M && M->BrushSettings.bPaintAO) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.bPaintAO = (S == ECheckBoxState::Checked); } })
				[
					SNew(STextBlock).Text(LOCTEXT("ChkAO", "AO (осветление)"))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.0f).MaxValue(1.0f).MinSliderValue(0.0f).MaxSliderValue(1.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->BrushSettings.TargetAO : 1.0f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.TargetAO = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.TargetAO = FMath::Clamp(V, 0.0f, 1.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)
		[
			SNew(SCheckBox)
			.ToolTipText(LOCTEXT("ChkFlatNormTip", "Выравнивает запечённые чёрные полосы/стыки в Normal Map к плоской нормали (убирает следы удалённых волос Tripo на шее, груди и плечах)."))
			.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (M && M->BrushSettings.bFlattenNormals) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->BrushSettings.bFlattenNormals = (S == ECheckBoxState::Checked); } })
			[
				SNew(STextBlock).Text(LOCTEXT("ChkFlatNorm", "Сгладить Normal Map (убрать швы Tripo)"))
			]
		];
}

TSharedRef<SWidget> FIsrionMeshPaintEditorToolkit::BuildHairStudioTab()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(STextBlock).Text(LOCTEXT("HairPresetLbl", "Пресет натурального цвета:")).Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 6.0f)
		[
			SNew(SComboBox<TSharedPtr<FString>>)
			.OptionsSource(&HairPresetOptions)
			.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item) { return SNew(STextBlock).Text(FText::FromString(*Item)); })
			.OnSelectionChanged_Lambda([this](TSharedPtr<FString> NewSel, ESelectInfo::Type)
			{
				const int32 Idx = HairPresetOptions.IndexOfByKey(NewSel);
				if (Idx != INDEX_NONE)
				{
					if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
					{
						M->SelectHairPreset(static_cast<EIsrionHairPreset>(Idx));
					}
				}
			})
			[
				SNew(STextBlock).Text_Lambda([this]()
				{
					UIsrionMeshPaintEditorMode* M = GetPaintMode();
					const int32 Idx = M ? static_cast<int32>(M->HairSettings.Preset) : 1;
					return HairPresetOptions.IsValidIndex(Idx) ? FText::FromString(*HairPresetOptions[Idx]) : FText::FromString(TEXT("Горький эспрессо"));
				})
			]
		]

		// Root / Mid / Tip Color Pickers
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			MakeColorPickerButton(
				[this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.RootColor : FLinearColor::Black; },
				[this](const FLinearColor& C) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.RootColor = C; M->HairSettings.Preset = EIsrionHairPreset::Custom; } },
				LOCTEXT("RootColLbl", "Цвет корней (Root)"),
				LOCTEXT("RootColTip", "Глубокий оттенок у пробора и корней.")
			)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			MakeColorPickerButton(
				[this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.MidColor : FLinearColor::Black; },
				[this](const FLinearColor& C) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.MidColor = C; M->HairSettings.Preset = EIsrionHairPreset::Custom; } },
				LOCTEXT("MidColLbl", "Основной цвет (Mid)"),
				LOCTEXT("MidColTip", "Основной цвет длины волос.")
			)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			MakeColorPickerButton(
				[this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.TipColor : FLinearColor::Black; },
				[this](const FLinearColor& C) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.TipColor = C; M->HairSettings.Preset = EIsrionHairPreset::Custom; } },
				LOCTEXT("TipColLbl", "Цвет кончиков (Tip)"),
				LOCTEXT("TipColTip", "Светлый/выгоревший оттенок на концах прядей.")
			)
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f) [ SNew(SSeparator) ]

		// Hair Strands & Realism Sliders
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("FreqLbl", "Тонкость волосков")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(40.0f).MaxValue(600.0f).MinSliderValue(60.0f).MaxSliderValue(450.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.StrandFrequency : 210.0f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.StrandFrequency = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.StrandFrequency = FMath::Clamp(V, 40.0f, 600.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("ConLbl", "Контраст волосков")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.0f).MaxValue(1.0f).MinSliderValue(0.0f).MaxSliderValue(1.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.StrandContrast : 0.42f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.StrandContrast = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.StrandContrast = FMath::Clamp(V, 0.0f, 1.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("NrmLbl", "Рельеф Normal Map")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.0f).MaxValue(1.0f).MinSliderValue(0.0f).MaxSliderValue(1.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.NormalStrandStrength : 0.65f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.NormalStrandStrength = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.NormalStrandStrength = FMath::Clamp(V, 0.0f, 1.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("HRoughLbl", "Глянец (Roughness)")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.12f).MaxValue(0.85f).MinSliderValue(0.15f).MaxSliderValue(0.80f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.HairBaseRoughness : 0.34f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.HairBaseRoughness = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.HairBaseRoughness = FMath::Clamp(V, 0.12f, 0.85f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("SheenLbl", "Сила блика (Sheen)")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.0f).MaxValue(1.0f).MinSliderValue(0.0f).MaxSliderValue(1.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.HairSpecularSheen : 0.42f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.HairSpecularSheen = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.HairSpecularSheen = FMath::Clamp(V, 0.0f, 1.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("HueLbl", "Оттенок (Hue°)")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(-180.0f).MaxValue(180.0f).MinSliderValue(-180.0f).MaxSliderValue(180.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.HueShiftDeg : 0.0f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.HueShiftDeg = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.HueShiftDeg = FMath::Clamp(V, -180.0f, 180.0f); } })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center) [ SNew(STextBlock).Text(LOCTEXT("SatLbl", "Насыщенность")) ]
			+ SHorizontalBox::Slot().FillWidth(0.45f)
			[
				SNew(SNumericEntryBox<float>).MinValue(0.0f).MaxValue(2.0f).MinSliderValue(0.0f).MaxSliderValue(2.0f).AllowSpin(true)
				.Value_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return M ? M->HairSettings.SaturationScale : 1.0f; })
				.OnValueChanged_Lambda([this](float V) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.SaturationScale = V; } })
				.OnValueCommitted_Lambda([this](float V, ETextCommit::Type) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.SaturationScale = FMath::Clamp(V, 0.0f, 2.0f); } })
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(SCheckBox)
			.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (!M || M->HairSettings.bUseWorldGravityFlow) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.bUseWorldGravityFlow = (S == ECheckBoxState::Checked); } })
			[
				SNew(STextBlock).Text(LOCTEXT("GravFlowChk", "Поток волосков по 3D-гравитации (Tripo)"))
			]
		]

		// Shared-Atlas Hair Mask Block
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.60f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (M && M->HairSettings.bRestrictToHairMask) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->HairSettings.bRestrictToHairMask = (S == ECheckBoxState::Checked); } })
				[
					SNew(STextBlock).Text(LOCTEXT("MaskOnlyChk", "Только в маске волос"))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(0.40f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { UIsrionMeshPaintEditorMode* M = GetPaintMode(); return (M && M->GetShowHairMaskOverlay()) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->SetShowHairMaskOverlay(S == ECheckBoxState::Checked); } })
				[
					SNew(STextBlock).Text(LOCTEXT("ShowMaskChk", "Показать маску"))
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Italic", 8))
			.Text_Lambda([this]()
			{
				UIsrionMeshPaintEditorMode* M = GetPaintMode();
				const int32 Px = M ? M->GetHairMaskPixelCount() : 0;
				return FText::FromString(Px > 0
					? FString::Printf(TEXT("Маска волос: %d пикс. (розовая подсветка)"), Px)
					: TEXT("Маска пуста (для отдельного меша волос оставьте галочку снятой)."));
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.35f).Padding(0.0f, 0.0f, 2.0f, 0.0f)
			[
				SNew(SBorder).Padding(2.0f).BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor_Lambda([this]()
				{
					UIsrionMeshPaintEditorMode* M = GetPaintMode();
					const bool bOn = M && M->BrushSettings.ActiveTool == EIsrionPaintTool::HairMaskBrush;
					return bOn ? FLinearColor(0.95f, 0.20f, 0.75f, 1.0f) : FLinearColor(0.10f, 0.10f, 0.10f, 0.5f);
				})
				[
					SNew(SButton).HAlign(HAlign_Center)
					.ToolTipText(LOCTEXT("HairMaskTip", "Кисть маски: ЛКМ — отметить волосы розовым, Shift+ЛКМ — стереть."))
					.OnClicked_Lambda([this]() -> FReply
					{
						if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
						{
							M->BrushSettings.ActiveTool = EIsrionPaintTool::HairMaskBrush;
							M->HairSettings.bRestrictToHairMask = true;
							M->SetShowHairMaskOverlay(true);
							M->StatusMessage = M->GetActiveToolHint();
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Text(LOCTEXT("HairMaskBtn", "Кисть маски"))
					]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(0.35f).Padding(1.0f, 0.0f)
			[
				SNew(SBorder).Padding(2.0f).BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor_Lambda([this]()
				{
					UIsrionMeshPaintEditorMode* M = GetPaintMode();
					const bool bOn = M && M->BrushSettings.ActiveTool == EIsrionPaintTool::HairAutoMask;
					return bOn ? FLinearColor(0.95f, 0.20f, 0.75f, 1.0f) : FLinearColor(0.10f, 0.10f, 0.10f, 0.5f);
				})
				[
					SNew(SButton).HAlign(HAlign_Center)
					.ToolTipText(LOCTEXT("HairAutoMaskTip", "Кликните по волосам на модели — автоматически выделит область волос по цвету."))
					.OnClicked_Lambda([this]() -> FReply
					{
						if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
						{
							M->BrushSettings.ActiveTool = EIsrionPaintTool::HairAutoMask;
							M->HairSettings.bRestrictToHairMask = true;
							M->SetShowHairMaskOverlay(true);
							M->StatusMessage = M->GetActiveToolHint();
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Text(LOCTEXT("HairAutoMaskBtn", "Авто-маска"))
					]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(0.30f).Padding(2.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBorder).Padding(2.0f).BorderImage(FAppStyle::GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.10f, 0.10f, 0.10f, 0.5f))
				[
					SNew(SButton).HAlign(HAlign_Center)
					.OnClicked_Lambda([this]() -> FReply
					{
						if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { M->ClearHairMask(); }
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Text(LOCTEXT("ClearMaskBtn", "Сброс"))
					]
				]
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f) [ SNew(SSeparator) ]

		// Action Buttons
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SButton).HAlign(HAlign_Center)
			.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
			.ToolTipText(LOCTEXT("ApplyHairTip", "Генерирует чёткие волосинки, Normal Map, глянцевый Roughness и градиент Корни->Кончики."))
			.OnClicked_Lambda([this]() -> FReply
			{
				if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { FString Msg; M->ApplyHairStudio(Msg); }
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(LOCTEXT("ApplyHairBtn", "Применить реализм волос"))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(0.0f, 0.0f, 2.0f, 0.0f)
			[
				SNew(SBorder).Padding(2.0f).BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor_Lambda([this]()
				{
					UIsrionMeshPaintEditorMode* M = GetPaintMode();
					const bool bOn = M && M->BrushSettings.ActiveTool == EIsrionPaintTool::HairStrandBrush;
					return bOn ? FLinearColor(0.14f, 0.55f, 1.0f, 1.0f) : FLinearColor(0.10f, 0.10f, 0.10f, 0.5f);
				})
				[
					SNew(SButton).HAlign(HAlign_Center)
					.ToolTipText(LOCTEXT("StrandBrushTip", "Активирует ручную кисть прядей волос для доводки."))
					.OnClicked_Lambda([this]() -> FReply
					{
						if (UIsrionMeshPaintEditorMode* M = GetPaintMode())
						{
							M->BrushSettings.ActiveTool = EIsrionPaintTool::HairStrandBrush;
							M->SetActiveColor(M->HairSettings.MidColor);
							M->SetShowHairMaskOverlay(false);
							M->StatusMessage = M->GetActiveToolHint();
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Text(LOCTEXT("StrandBrushBtn", "Кисть прядей"))
					]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(2.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton).HAlign(HAlign_Center)
				.ToolTipText(LOCTEXT("ResetHairTip", "Сбрасывает текстуры волос к исходному бэкапу."))
				.OnClicked_Lambda([this]() -> FReply
				{
					if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { FString Msg; M->ResetHairToBackup(Msg); }
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("ResetHairBtn", "Сброс волос"))
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)
		[
			SNew(SButton).HAlign(HAlign_Center)
			.ToolTipText(LOCTEXT("UpgradeMatTip", "Создаёт Two-Sided материал с Anisotropy и Specular бликом и назначает его этому слоту."))
			.OnClicked_Lambda([this]() -> FReply
			{
				if (UIsrionMeshPaintEditorMode* M = GetPaintMode()) { FString Msg; M->UpgradeHairShader(Msg); }
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(LOCTEXT("UpgradeMatBtn", "Улучшить шейдер волос (Anisotropic MI)"))
			]
		];
}

#undef LOCTEXT_NAMESPACE
