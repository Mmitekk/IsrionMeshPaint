// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IsrionMeshPaintDataTypes.generated.h"

/** Активная вкладка панели Isrion Mesh Paint. */
UENUM(BlueprintType)
enum class EIsrionPaintTab : uint8
{
	MeshPaint UMETA(DisplayName = "Кисть и PBR", ToolTip = "Кисть покраски текстур, клон-штамп, лечение пятен Tripo, заливка и настройка Metallic/Roughness/AO."),
	HairStudio UMETA(DisplayName = "Волосы", ToolTip = "Специализированные инструменты придания реализма волосам: пряди, нормали, глянец, корни/кончики и шейдер.")
};

/** Инструмент покраски текстуры в 3D-пространстве меша. */
UENUM(BlueprintType)
enum class EIsrionPaintTool : uint8
{
	Brush UMETA(DisplayName = "Кисть", ToolTip = "Рисует выбранным цветом и PBR-параметрами (Roughness/Metallic/AO) по поверхности сетки."),
	CloneStamp UMETA(DisplayName = "Клон-штамп (Ctrl+ЛКМ)", ToolTip = "Копирует чистый участок текстуры (задаётся Ctrl+ЛКМ) поверх чёрных пятен или артефактов Tripo."),
	SmudgeBlur UMETA(DisplayName = "Размытие / Смягчение", ToolTip = "Плавно сглаживает мутные переходы, швы и резкие границы на текстуре."),
	HealInpaint UMETA(DisplayName = "Лечить пятно", ToolTip = "Автоматически закрашивает тёмное пятно под кистью чистым цветом окружающего кольца поверхности."),
	Eyedropper UMETA(DisplayName = "Пипетка (Shift+ЛКМ)", ToolTip = "Снимает цвет и PBR-значения с точки на поверхности в палитру."),
	FillUVIsland UMETA(DisplayName = "Залить UV-остров", ToolTip = "Заливает весь связный UV-сегмент/остров сетки под курсором."),
	FillColorWand UMETA(DisplayName = "Залить по цвету", ToolTip = "Заливает связную область схожего цвета (как Magic Wand) в пределах допуска."),
	FillMaterialSlot UMETA(DisplayName = "Залить весь слот", ToolTip = "Заливает все треугольники активного слота материала."),
	EraseToBackup UMETA(DisplayName = "Ластик к оригиналу", ToolTip = "Возвращает область под кистью к состоянию из резервной копии (бэкапа)."),
	Freckles UMETA(DisplayName = "Веснушки", ToolTip = "Натурально рассыпает органичные веснушки по лицу (носу, щекам) с разным размером и мягким наложением на тон кожи."),
	Blush UMETA(DisplayName = "Румяна", ToolTip = "Мягкая косметическая аэрограф-кисть для румян: деликатно тонирует щёки и нос, сохраняя светотень и веснушки под кожей."),
	HairStrandBrush UMETA(DisplayName = "Кисть прядей волос", ToolTip = "Рисует направленные волоски по движению мыши одновременно в BaseColor, Normal и Roughness."),
	HairMaskBrush UMETA(DisplayName = "Кисть маски волос", ToolTip = "Помечает область волос на общем атласе тела (ЛКМ — добавить, Shift+ЛКМ — стереть)."),
	HairAutoMask UMETA(DisplayName = "Авто-маска волос", ToolTip = "Клик по волосам автоматически выделяет связную область волос по цвету.")
};

/** Пресет реалистичного окраса волос. */
UENUM(BlueprintType)
enum class EIsrionHairPreset : uint8
{
	ObsidianBlack UMETA(DisplayName = "Угольно-чёрный (без синевы)", ToolTip = "Насыщенный натуральный чёрный цвет волос без синего отлива (как у Йеннифэр / на фото Люсии) с мягким шелковистым блеском."),
	RavenBlack UMETA(DisplayName = "Вороное крыло (с синим отливом)", ToolTip = "Глубокий чёрный с холодным синеватым отливом воронова крыла."),
	EspressoBrown UMETA(DisplayName = "Горький эспрессо", ToolTip = "Тёмно-коричневый шатен, естественно подходящий под модель Люсии."),
	WarmChestnut UMETA(DisplayName = "Тёплый каштан", ToolTip = "Насыщенный каштановый оттенок с тёплыми золотистыми кончиками."),
	AuburnCopper UMETA(DisplayName = "Медно-рыжий", ToolTip = "Яркий медный/рыжий цвет с тёмными корнями."),
	HoneyBlonde UMETA(DisplayName = "Медовый блонд", ToolTip = "Тёплый пшенично-медовый блонд с затемнёнными корнями."),
	AshBlonde UMETA(DisplayName = "Пепельный блонд", ToolTip = "Холодный натуральный русый / пепельный блонд."),
	SilverWhite UMETA(DisplayName = "Серебристый седой", ToolTip = "Платиновый / серебристый цвет волос."),
	Custom UMETA(DisplayName = "Свой цвет", ToolTip = "Пользовательские цвета корней, середины и кончиков.")
};

/** Настройки кисти и PBR-каналов для вкладки «Кисть и PBR». */
USTRUCT(BlueprintType)
struct ISRIONMESHPAINT_API FIsrionMeshPaintBrushSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Brush", meta = (DisplayName = "Инструмент", ToolTip = "Активный инструмент редактирования текстуры на меше."))
	EIsrionPaintTool ActiveTool = EIsrionPaintTool::Brush;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Brush", meta = (DisplayName = "Радиус кисти (см)", ToolTip = "Мировой радиус кисти на поверхности сетки (см, от 0.01 см / 0.1 мм). Клавиши [ и ].", ClampMin = "0.01", ClampMax = "50.0"))
	float BrushRadiusCm = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Brush", meta = (DisplayName = "Сила (прозрачность)", ToolTip = "Интенсивность наложения цвета/PBR за один шаг (0..1).", ClampMin = "0.02", ClampMax = "1.0"))
	float BrushStrength = 0.78f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Brush", meta = (DisplayName = "Мягкость края", ToolTip = "Плавность затухания от центра кисти к краю (0 = жёстко, 1 = максимально мягко).", ClampMin = "0.0", ClampMax = "1.0"))
	float BrushFalloff = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Brush", meta = (DisplayName = "Цвет кисти", ToolTip = "Основной цвет (BaseColor) для рисования и заливки."))
	FLinearColor PaintColor = FLinearColor(0.18f, 0.42f, 0.78f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PBR", meta = (DisplayName = "Красить BaseColor", ToolTip = "Изменять базовый цвет (альбедо) текстуры."))
	bool bPaintBaseColor = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PBR", meta = (DisplayName = "Красить Roughness (шероховатость)", ToolTip = "Одновременно задавать матовость/глянец (0 = зеркало, 1 = полностью матовый) в канале G карты RM."))
	bool bPaintRoughness = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PBR", meta = (DisplayName = "Значение Roughness", ToolTip = "Целевая шероховатость (0 = глянец/металл, 0.35 = кожа/волосы, 0.85 = грубая ткань).", ClampMin = "0.0", ClampMax = "1.0"))
	float TargetRoughness = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PBR", meta = (DisplayName = "Красить Metallic (металличность)", ToolTip = "Задавать металличность поверхности (0 = диэлектрик/ткань/кожа, 1 = чистый металл) в канале B карты RM."))
	bool bPaintMetallic = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PBR", meta = (DisplayName = "Значение Metallic", ToolTip = "Целевая металличность (0..1).", ClampMin = "0.0", ClampMax = "1.0"))
	float TargetMetallic = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PBR", meta = (DisplayName = "Красить AO (затенение)", ToolTip = "Корректировать Ambient Occlusion в канале R карты RM (полезно для осветления чёрных теней Tripo!)."))
	bool bPaintAO = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PBR", meta = (DisplayName = "Значение AO", ToolTip = "Целевой Ambient Occlusion (1.0 = без искусственного затемнения).", ClampMin = "0.0", ClampMax = "1.0"))
	float TargetAO = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PBR", meta = (DisplayName = "Сгладить Normal Map", ToolTip = "Выравнивает запечённые швы/полосы от волос Tripo в Normal Map к плоской нормали (128,128,255)."))
	bool bFlattenNormals = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fill", meta = (DisplayName = "Допуск заливки по цвету", ToolTip = "Порог сходства цвета для инструмента «Залить по цвету».", ClampMin = "0.02", ClampMax = "0.60"))
	float ColorWandTolerance = 0.14f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Options", meta = (DisplayName = "Только передняя поверхность", ToolTip = "Защищает обратную сторону тонких деталей от пробивания кистью насквозь."))
	bool bSurfaceNormalCheck = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Options", meta = (DisplayName = "Симметрия по X", ToolTip = "Зеркально дублирует мазок по левой и правой стороне модели."))
	bool bMirrorSymmetryX = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Freckles", meta = (DisplayName = "Цвет веснушек", ToolTip = "Базовый тёплый оттенок веснушек (смешивается с тоном кожи с лёгкой органичной вариацией)."))
	FLinearColor FreckleColor = FLinearColor(0.24f, 0.11f, 0.055f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Freckles", meta = (DisplayName = "Плотность веснушек", ToolTip = "Количество веснушек на один клик/мазок кисти (0.1 = редкие, 1.0 = густая россыпь).", ClampMin = "0.10", ClampMax = "1.0"))
	float FreckleDensity = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Freckles", meta = (DisplayName = "Размер веснушек (см)", ToolTip = "Средний радиус одной веснушки в см (0.06..0.11 см — натуральные веснушки на лице).", ClampMin = "0.02", ClampMax = "0.35"))
	float FreckleSizeCm = 0.085f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blush", meta = (DisplayName = "Цвет румян", ToolTip = "Мягкий косметический оттенок румян (персиковый, розовый, коралловый, ягодный)."))
	FLinearColor BlushColor = FLinearColor(0.84f, 0.34f, 0.26f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blush", meta = (DisplayName = "Мягкость растушёвки", ToolTip = "Плавность перехода румян в кожу (0.2 = концентрированно, 1.0 = максимально воздушный аэрограф).", ClampMin = "0.20", ClampMax = "1.0"))
	float BlushSoftness = 0.78f;
};

/** Настройки студии реализма волос для вкладки «Волосы». */
USTRUCT(BlueprintType)
struct ISRIONMESHPAINT_API FIsrionHairStudioSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair", meta = (DisplayName = "Пресет цвета волос", ToolTip = "Готовая палитра натурального цвета корней, длины и кончиков."))
	EIsrionHairPreset Preset = EIsrionHairPreset::EspressoBrown;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Color", meta = (DisplayName = "Цвет корней (Root)", ToolTip = "Более тёмный глубокий цвет у пробора и корней."))
	FLinearColor RootColor = FLinearColor(0.035f, 0.024f, 0.020f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Color", meta = (DisplayName = "Основной цвет (Mid)", ToolTip = "Главный оттенок основной массы волос."))
	FLinearColor MidColor = FLinearColor(0.075f, 0.050f, 0.042f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Color", meta = (DisplayName = "Цвет кончиков (Tip)", ToolTip = "Слегка более светлый/выгоревший оттенок на концах прядей."))
	FLinearColor TipColor = FLinearColor(0.110f, 0.075f, 0.060f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Color", meta = (DisplayName = "Длина корней", ToolTip = "Доля высоты от макушки, занимаемая корнями.", ClampMin = "0.0", ClampMax = "0.6"))
	float RootExtent = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Color", meta = (DisplayName = "Длина кончиков", ToolTip = "Доля нижней части волос, переходящая в цвет кончиков.", ClampMin = "0.0", ClampMax = "0.6"))
	float TipExtent = 0.28f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Color", meta = (DisplayName = "Сдвиг тона (Hue°)", ToolTip = "Точная подстройка оттенка в градусах.", ClampMin = "-180.0", ClampMax = "180.0"))
	float HueShiftDeg = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Color", meta = (DisplayName = "Насыщенность", ToolTip = "Множитель насыщенности цвета волос.", ClampMin = "0.0", ClampMax = "2.0"))
	float SaturationScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Color", meta = (DisplayName = "Яркость", ToolTip = "Сдвиг общей яркости волос.", ClampMin = "-0.4", ClampMax = "0.4"))
	float BrightnessOffset = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Strands", meta = (DisplayName = "Частота волосков", ToolTip = "Плотность генерации тонких волосков (чем выше — тем мельче отдельные волосинки).", ClampMin = "40.0", ClampMax = "600.0"))
	float StrandFrequency = 210.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Strands", meta = (DisplayName = "Контраст волосков", ToolTip = "Чёткость прорисовки отдельных волосков и борозд между прядями.", ClampMin = "0.0", ClampMax = "1.0"))
	float StrandContrast = 0.42f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Strands", meta = (DisplayName = "Вариация оттенка прядей", ToolTip = "Небольшая естественная разница яркости/теплоты между соседними прядями.", ClampMin = "0.0", ClampMax = "0.6"))
	float StrandColorVariation = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Strands", meta = (DisplayName = "Сохранять тени Tripo", ToolTip = "Доля исходного затенения Tripo (складки/глубина), сохраняемая под текстурой волосков.", ClampMin = "0.0", ClampMax = "1.0"))
	float PreserveOriginalShading = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Strands", meta = (DisplayName = "Направление по 3D-гравитации", ToolTip = "Вычисляет направление волосков вдоль 3D-вектора вниз (-Z) на каждом треугольнике (идеально для повёрнутых UV-островов Tripo!)."))
	bool bUseWorldGravityFlow = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|PBR", meta = (DisplayName = "Рельеф нормалей (Normal)", ToolTip = "Сила микро-бороздок волосков, записываемых в Normal Map.", ClampMin = "0.0", ClampMax = "1.0"))
	float NormalStrandStrength = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|PBR", meta = (DisplayName = "Глянец волос (Roughness)", ToolTip = "Базовая шероховатость волос (0.28..0.42 даёт живой шелковистый блеск вместо матовой глины).", ClampMin = "0.12", ClampMax = "0.85"))
	float HairBaseRoughness = 0.34f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|PBR", meta = (DisplayName = "Вариация глянца", ToolTip = "Разница Roughness между отдельными волосками для живого перелива на свету.", ClampMin = "0.0", ClampMax = "0.35"))
	float HairRoughnessVariation = 0.14f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|PBR", meta = (DisplayName = "Сила блика (Sheen)", ToolTip = "Интенсивность анизотропного светового перелива поперёк прядей.", ClampMin = "0.0", ClampMax = "1.0"))
	float HairSpecularSheen = 0.42f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|PBR", meta = (DisplayName = "Высота полосы блика", ToolTip = "Относительная высота основной световой дуги на волосах (0=кончики, 1=макушка).", ClampMin = "0.15", ClampMax = "0.9"))
	float HairSheenBandHeight = 0.58f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hair|Mask", meta = (DisplayName = "Только внутри маски волос", ToolTip = "Ограничивает генерацию волос закрашенной маской (обязательно включайте на цельном атласе тела, чтобы не перекрасить лицо/одежду!)."))
	bool bRestrictToHairMask = false;

	void ApplyPreset(EIsrionHairPreset InPreset)
	{
		Preset = InPreset;
		switch (InPreset)
		{
		case EIsrionHairPreset::ObsidianBlack:
			RootColor = FLinearColor(0.0045f, 0.0040f, 0.0036f, 1.0f);
			MidColor  = FLinearColor(0.0095f, 0.0082f, 0.0072f, 1.0f);
			TipColor  = FLinearColor(0.0165f, 0.0142f, 0.0122f, 1.0f);
			HairBaseRoughness = 0.30f; HairSpecularSheen = 0.22f;
			break;
		case EIsrionHairPreset::RavenBlack:
			RootColor = FLinearColor(0.008f, 0.008f, 0.011f, 1.0f);
			MidColor  = FLinearColor(0.016f, 0.016f, 0.022f, 1.0f);
			TipColor  = FLinearColor(0.030f, 0.028f, 0.036f, 1.0f);
			HairBaseRoughness = 0.28f; HairSpecularSheen = 0.52f;
			break;
		case EIsrionHairPreset::EspressoBrown:
			RootColor = FLinearColor(0.018f, 0.011f, 0.008f, 1.0f);
			MidColor  = FLinearColor(0.038f, 0.023f, 0.017f, 1.0f);
			TipColor  = FLinearColor(0.065f, 0.040f, 0.028f, 1.0f);
			HairBaseRoughness = 0.32f; HairSpecularSheen = 0.46f;
			break;
		case EIsrionHairPreset::WarmChestnut:
			RootColor = FLinearColor(0.075f, 0.038f, 0.022f, 1.0f);
			MidColor  = FLinearColor(0.165f, 0.085f, 0.045f, 1.0f);
			TipColor  = FLinearColor(0.240f, 0.135f, 0.072f, 1.0f);
			HairBaseRoughness = 0.35f; HairSpecularSheen = 0.42f;
			break;
		case EIsrionHairPreset::AuburnCopper:
			RootColor = FLinearColor(0.140f, 0.045f, 0.020f, 1.0f);
			MidColor  = FLinearColor(0.320f, 0.105f, 0.035f, 1.0f);
			TipColor  = FLinearColor(0.450f, 0.175f, 0.055f, 1.0f);
			HairBaseRoughness = 0.34f; HairSpecularSheen = 0.45f;
			break;
		case EIsrionHairPreset::HoneyBlonde:
			RootColor = FLinearColor(0.160f, 0.115f, 0.065f, 1.0f);
			MidColor  = FLinearColor(0.420f, 0.310f, 0.165f, 1.0f);
			TipColor  = FLinearColor(0.580f, 0.455f, 0.255f, 1.0f);
			HairBaseRoughness = 0.36f; HairSpecularSheen = 0.46f;
			break;
		case EIsrionHairPreset::AshBlonde:
			RootColor = FLinearColor(0.135f, 0.125f, 0.110f, 1.0f);
			MidColor  = FLinearColor(0.310f, 0.285f, 0.245f, 1.0f);
			TipColor  = FLinearColor(0.440f, 0.410f, 0.365f, 1.0f);
			HairBaseRoughness = 0.38f; HairSpecularSheen = 0.40f;
			break;
		case EIsrionHairPreset::SilverWhite:
			RootColor = FLinearColor(0.240f, 0.245f, 0.265f, 1.0f);
			MidColor  = FLinearColor(0.490f, 0.500f, 0.530f, 1.0f);
			TipColor  = FLinearColor(0.660f, 0.675f, 0.710f, 1.0f);
			HairBaseRoughness = 0.34f; HairSpecularSheen = 0.48f;
			break;
		case EIsrionHairPreset::Custom:
		default:
			break;
		}
	}
};
