// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#include "IsrionMeshPaintModule.h"

DEFINE_LOG_CATEGORY(LogIsrionMeshPaint);

void FIsrionMeshPaintModule::StartupModule()
{
	UE_LOG(LogIsrionMeshPaint, Log, TEXT("[IsrionMeshPaint] Runtime Module Started"));
}

void FIsrionMeshPaintModule::ShutdownModule()
{
	UE_LOG(LogIsrionMeshPaint, Log, TEXT("[IsrionMeshPaint] Runtime Module Shutdown"));
}

IMPLEMENT_MODULE(FIsrionMeshPaintModule, IsrionMeshPaint)
