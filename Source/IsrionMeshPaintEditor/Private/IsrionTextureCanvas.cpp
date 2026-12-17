// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#include "IsrionTextureCanvas.h"
#include "IsrionMeshPaintModule.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "StaticMeshResources.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/MeshComponent.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "Factories/MaterialFactoryNew.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "TextureResource.h"

namespace IsrionCanvasHelpers
{
	static bool SavePackageToDisk(UPackage* Package, UObject* Asset)
	{
		if (!Package || !Asset)
		{
			return false;
		}
		Package->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Asset);
		const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		return UPackage::SavePackage(Package, Asset, *FileName, SaveArgs);
	}

	static FString ResolveUniqueAssetName(const FString& PackagePath, const FString& BaseName)
	{
		FString Candidate = BaseName;
		int32 Suffix = 1;
		while (FPackageName::DoesPackageExist(FPaths::Combine(PackagePath, Candidate)))
		{
			Candidate = FString::Printf(TEXT("%s_%d"), *BaseName, Suffix++);
		}
		return Candidate;
	}

	static uint32 HashFloat2D(float X, float Y)
	{
		const int32 IX = FMath::RoundToInt(X * 2048.0f);
		const int32 IY = FMath::RoundToInt(Y * 2048.0f);
		return HashCombine(::GetTypeHash(IX), ::GetTypeHash(IY));
	}

	static uint64 MakeQuantizedUVEdgeKey(const FVector2f& A, const FVector2f& B)
	{
		const uint32 HA = HashFloat2D(A.X, A.Y);
		const uint32 HB = HashFloat2D(B.X, B.Y);
		const uint32 Lo = FMath::Min(HA, HB);
		const uint32 Hi = FMath::Max(HA, HB);
		return (static_cast<uint64>(Lo) << 32) | static_cast<uint64>(Hi);
	}

	static float Hash2D01(float X, float Y)
	{
		const float Dot = X * 127.1f + Y * 311.7f;
		const float S = FMath::Sin(Dot) * 43758.5453f;
		return S - FMath::FloorToFloat(S);
	}

	static float ValueNoise1D(float X)
	{
		const float I = FMath::FloorToFloat(X);
		const float F = X - I;
		const float U = F * F * (3.0f - 2.0f * F);
		const float A = Hash2D01(I, 17.0f);
		const float B = Hash2D01(I + 1.0f, 17.0f);
		return FMath::Lerp(A, B, U);
	}

	static float ValueNoise2D(float X, float Y)
	{
		const float IX = FMath::FloorToFloat(X);
		const float IY = FMath::FloorToFloat(Y);
		const float FX = X - IX;
		const float FY = Y - IY;
		const float UX = FX * FX * (3.0f - 2.0f * FX);
		const float UY = FY * FY * (3.0f - 2.0f * FY);

		const float N00 = Hash2D01(IX, IY);
		const float N10 = Hash2D01(IX + 1.0f, IY);
		const float N01 = Hash2D01(IX, IY + 1.0f);
		const float N11 = Hash2D01(IX + 1.0f, IY + 1.0f);
		return FMath::Lerp(FMath::Lerp(N00, N10, UX), FMath::Lerp(N01, N11, UX), UY);
	}

	static bool RayTriangleIntersect(
		const FVector3f& Orig,
		const FVector3f& Dir,
		const FVector3f& V0,
		const FVector3f& V1,
		const FVector3f& V2,
		float& OutT,
		float& OutU,
		float& OutV)
	{
		const FVector3f E1 = V1 - V0;
		const FVector3f E2 = V2 - V0;
		const FVector3f P = FVector3f::CrossProduct(Dir, E2);
		const float Det = FVector3f::DotProduct(E1, P);
		if (FMath::Abs(Det) < 1e-6f)
		{
			return false;
		}
		const float InvDet = 1.0f / Det;
		const FVector3f T = Orig - V0;
		const float U = FVector3f::DotProduct(T, P) * InvDet;
		if (U < -1e-4f || U > 1.0001f)
		{
			return false;
		}
		const FVector3f Q = FVector3f::CrossProduct(T, E1);
		const float V = FVector3f::DotProduct(Dir, Q) * InvDet;
		if (V < -1e-4f || U + V > 1.0001f)
		{
			return false;
		}
		const float Dist = FVector3f::DotProduct(E2, Q) * InvDet;
		if (Dist < 0.01f)
		{
			return false;
		}
		OutT = Dist;
		OutU = FMath::Clamp(U, 0.0f, 1.0f);
		OutV = FMath::Clamp(V, 0.0f, 1.0f - OutU);
		return true;
	}

	static FVector2f ComputeTriangleGravityFlowUV(const FIsrionPaintTri& Tri)
	{
		// Project world -Z onto triangle tangent plane, then convert to UV delta
		const FVector3f P0 = Tri.Pos[0];
		const FVector3f E1 = Tri.Pos[1] - P0;
		const FVector3f E2 = Tri.Pos[2] - P0;
		const FVector2f dUV1 = Tri.UV[1] - Tri.UV[0];
		const FVector2f dUV2 = Tri.UV[2] - Tri.UV[0];

		const FVector3f Down(0.0f, 0.0f, -1.0f);
		const FVector3f DownTan = (Down - Tri.FaceNormal * FVector3f::DotProduct(Down, Tri.FaceNormal));
		if (DownTan.SizeSquared() < 1e-5f)
		{
			return FVector2f(0.0f, 1.0f);
		}

		// Solve alpha * E1 + beta * E2 ~= DownTan in least-squares / 2x2 metric
		const float G11 = FVector3f::DotProduct(E1, E1);
		const float G12 = FVector3f::DotProduct(E1, E2);
		const float G22 = FVector3f::DotProduct(E2, E2);
		const float Det = G11 * G22 - G12 * G12;
		if (FMath::Abs(Det) < 1e-8f)
		{
			return FVector2f(0.0f, 1.0f);
		}
		const float R1 = FVector3f::DotProduct(DownTan, E1);
		const float R2 = FVector3f::DotProduct(DownTan, E2);
		const float Alpha = (R1 * G22 - R2 * G12) / Det;
		const float Beta = (G11 * R2 - G12 * R1) / Det;

		FVector2f FlowUV = dUV1 * Alpha + dUV2 * Beta;
		if (!FlowUV.Normalize())
		{
			return FVector2f(0.0f, 1.0f);
		}
		return FlowUV;
	}

	static bool RayIntersectsBox(const FVector3f& Orig, const FVector3f& InvDir, const FBox3f& Box)
	{
		float TMin = 0.0f;
		float TMax = FLT_MAX;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const float T1 = (Box.Min[Axis] - Orig[Axis]) * InvDir[Axis];
			const float T2 = (Box.Max[Axis] - Orig[Axis]) * InvDir[Axis];
			TMin = FMath::Max(TMin, FMath::Min(T1, T2));
			TMax = FMath::Min(TMax, FMath::Max(T1, T2));
		}
		return TMax >= TMin;
	}
}

// =================================================================================================
// FIsrionPaintMeshCache
// =================================================================================================

void FIsrionPaintMeshCache::Reset()
{
	Triangles.Reset();
	Chunks.Reset();
	MeshBounds = FBox3f(ForceInit);
	MaterialSlotCount = 0;
}

bool FIsrionPaintMeshCache::BuildFromStaticMesh(UStaticMesh* Mesh)
{
	Reset();
	if (!Mesh || !Mesh->GetRenderData() || Mesh->GetRenderData()->LODResources.Num() == 0)
	{
		return false;
	}

	const FStaticMeshLODResources& LOD = Mesh->GetRenderData()->LODResources[0];
	const FPositionVertexBuffer& PosVB = LOD.VertexBuffers.PositionVertexBuffer;
	const FStaticMeshVertexBuffer& VertVB = LOD.VertexBuffers.StaticMeshVertexBuffer;
	const FRawStaticIndexBuffer& IndexBuf = LOD.IndexBuffer;
	const int32 NumVerts = PosVB.GetNumVertices();
	const int32 NumIndices = IndexBuf.GetNumIndices();
	if (NumVerts == 0 || NumIndices < 3 || VertVB.GetNumTexCoords() == 0)
	{
		return false;
	}

	MaterialSlotCount = FMath::Max(1, Mesh->GetStaticMaterials().Num());
	FIndexArrayView Indices = IndexBuf.GetArrayView();
	Triangles.Reserve(NumIndices / 3);

	for (const FStaticMeshSection& Sec : LOD.Sections)
	{
		for (uint32 T = 0; T < Sec.NumTriangles; ++T)
		{
			const uint32 Base = Sec.FirstIndex + T * 3;
			if (Base + 2 >= static_cast<uint32>(NumIndices)) { break; }
			const uint32 I0 = Indices[Base + 0];
			const uint32 I1 = Indices[Base + 1];
			const uint32 I2 = Indices[Base + 2];
			if (I0 >= static_cast<uint32>(NumVerts) || I1 >= static_cast<uint32>(NumVerts) || I2 >= static_cast<uint32>(NumVerts))
			{
				continue;
			}

			FIsrionPaintTri Tri;
			Tri.Pos[0] = PosVB.VertexPosition(I0);
			Tri.Pos[1] = PosVB.VertexPosition(I1);
			Tri.Pos[2] = PosVB.VertexPosition(I2);
			Tri.Normal[0] = FVector3f(VertVB.VertexTangentZ(I0)).GetSafeNormal();
			Tri.Normal[1] = FVector3f(VertVB.VertexTangentZ(I1)).GetSafeNormal();
			Tri.Normal[2] = FVector3f(VertVB.VertexTangentZ(I2)).GetSafeNormal();
			Tri.UV[0] = VertVB.GetVertexUV(I0, 0);
			Tri.UV[1] = VertVB.GetVertexUV(I1, 0);
			Tri.UV[2] = VertVB.GetVertexUV(I2, 0);
			Tri.MaterialIndex = Sec.MaterialIndex;
			Tri.FaceNormal = FVector3f::CrossProduct(Tri.Pos[1] - Tri.Pos[0], Tri.Pos[2] - Tri.Pos[0]).GetSafeNormal();
			if (Tri.FaceNormal.IsNearlyZero())
			{
				Tri.FaceNormal = Tri.Normal[0];
			}
			Tri.FlowDirUV = IsrionCanvasHelpers::ComputeTriangleGravityFlowUV(Tri);
			Triangles.Add(Tri);
		}
	}

	FinalizeTopologyAndChunks();
	return Triangles.Num() > 0;
}

bool FIsrionPaintMeshCache::BuildFromSkeletalMesh(USkeletalMesh* Mesh)
{
	Reset();
	if (!Mesh)
	{
		return false;
	}
	const FSkeletalMeshRenderData* RenderData = Mesh->GetResourceForRendering();
	if (!RenderData || RenderData->LODRenderData.Num() == 0)
	{
		return false;
	}

	const FSkeletalMeshLODRenderData& LOD = RenderData->LODRenderData[0];
	const FPositionVertexBuffer& PosVB = LOD.StaticVertexBuffers.PositionVertexBuffer;
	const FStaticMeshVertexBuffer& VertVB = LOD.StaticVertexBuffers.StaticMeshVertexBuffer;
	const int32 NumVerts = PosVB.GetNumVertices();
	if (NumVerts == 0 || VertVB.GetNumTexCoords() == 0)
	{
		return false;
	}

	TArray<uint32> Indices;
	LOD.MultiSizeIndexContainer.GetIndexBuffer(Indices);
	if (Indices.Num() < 3)
	{
		return false;
	}

	MaterialSlotCount = FMath::Max(1, Mesh->GetMaterials().Num());
	Triangles.Reserve(Indices.Num() / 3);

	for (const FSkelMeshRenderSection& Sec : LOD.RenderSections)
	{
		for (uint32 T = 0; T < Sec.NumTriangles; ++T)
		{
			const uint32 Base = Sec.BaseIndex + T * 3;
			if (Base + 2 >= static_cast<uint32>(Indices.Num())) { break; }
			const uint32 I0 = Indices[Base + 0];
			const uint32 I1 = Indices[Base + 1];
			const uint32 I2 = Indices[Base + 2];
			if (I0 >= static_cast<uint32>(NumVerts) || I1 >= static_cast<uint32>(NumVerts) || I2 >= static_cast<uint32>(NumVerts))
			{
				continue;
			}

			FIsrionPaintTri Tri;
			Tri.Pos[0] = PosVB.VertexPosition(I0);
			Tri.Pos[1] = PosVB.VertexPosition(I1);
			Tri.Pos[2] = PosVB.VertexPosition(I2);
			Tri.Normal[0] = FVector3f(VertVB.VertexTangentZ(I0)).GetSafeNormal();
			Tri.Normal[1] = FVector3f(VertVB.VertexTangentZ(I1)).GetSafeNormal();
			Tri.Normal[2] = FVector3f(VertVB.VertexTangentZ(I2)).GetSafeNormal();
			Tri.UV[0] = VertVB.GetVertexUV(I0, 0);
			Tri.UV[1] = VertVB.GetVertexUV(I1, 0);
			Tri.UV[2] = VertVB.GetVertexUV(I2, 0);
			Tri.MaterialIndex = Sec.MaterialIndex;
			Tri.FaceNormal = FVector3f::CrossProduct(Tri.Pos[1] - Tri.Pos[0], Tri.Pos[2] - Tri.Pos[0]).GetSafeNormal();
			if (Tri.FaceNormal.IsNearlyZero())
			{
				Tri.FaceNormal = Tri.Normal[0];
			}
			Tri.FlowDirUV = IsrionCanvasHelpers::ComputeTriangleGravityFlowUV(Tri);
			Triangles.Add(Tri);
		}
	}

	FinalizeTopologyAndChunks();
	return Triangles.Num() > 0;
}

void FIsrionPaintMeshCache::FinalizeTopologyAndChunks()
{
	const int32 NumTris = Triangles.Num();
	if (NumTris == 0)
	{
		return;
	}

	MeshBounds = FBox3f(ForceInit);
	for (const FIsrionPaintTri& T : Triangles)
	{
		MeshBounds += T.Pos[0];
		MeshBounds += T.Pos[1];
		MeshBounds += T.Pos[2];
	}

	const float MinZ = MeshBounds.Min.Z;
	const float SpanZ = FMath::Max(1.0f, MeshBounds.Max.Z - MinZ);
	for (FIsrionPaintTri& T : Triangles)
	{
		const float AvgZ = (T.Pos[0].Z + T.Pos[1].Z + T.Pos[2].Z) / 3.0f;
		T.AvgNormZ = FMath::Clamp((AvgZ - MinZ) / SpanZ, 0.0f, 1.0f);
	}

	// Build UV island adjacency via shared quantized UV edges
	TMap<uint64, TArray<int32>> EdgeToTris;
	EdgeToTris.Reserve(NumTris * 2);
	for (int32 TID = 0; TID < NumTris; ++TID)
	{
		const FIsrionPaintTri& T = Triangles[TID];
		for (int32 e = 0; e < 3; ++e)
		{
			const uint64 Key = IsrionCanvasHelpers::MakeQuantizedUVEdgeKey(T.UV[e], T.UV[(e + 1) % 3]);
			EdgeToTris.FindOrAdd(Key).Add(TID);
		}
	}

	int32 NextIslandId = 0;
	TArray<int32> Queue;
	Queue.Reserve(1024);
	for (int32 StartTID = 0; StartTID < NumTris; ++StartTID)
	{
		if (Triangles[StartTID].UVIslandId >= 0)
		{
			continue;
		}
		const int32 IslandId = NextIslandId++;
		Triangles[StartTID].UVIslandId = IslandId;
		Queue.Reset();
		Queue.Add(StartTID);
		for (int32 q = 0; q < Queue.Num(); ++q)
		{
			const int32 Cur = Queue[q];
			const FIsrionPaintTri& T = Triangles[Cur];
			for (int32 e = 0; e < 3; ++e)
			{
				const uint64 Key = IsrionCanvasHelpers::MakeQuantizedUVEdgeKey(T.UV[e], T.UV[(e + 1) % 3]);
				if (const TArray<int32>* Adj = EdgeToTris.Find(Key))
				{
					for (int32 Other : *Adj)
					{
						if (Triangles[Other].UVIslandId < 0 && Triangles[Other].MaterialIndex == T.MaterialIndex)
						{
							Triangles[Other].UVIslandId = IslandId;
							Queue.Add(Other);
						}
					}
				}
			}
		}
	}

	// Build spatial chunks (8x8x8 grid cells)
	const FVector3f Extent = MeshBounds.GetSize();
	const FVector3f CellSize(
		FMath::Max(1.0f, Extent.X / 8.0f),
		FMath::Max(1.0f, Extent.Y / 8.0f),
		FMath::Max(1.0f, Extent.Z / 8.0f));

	TMap<FIntVector, int32> CellToChunk;
	for (int32 TID = 0; TID < NumTris; ++TID)
	{
		const FIsrionPaintTri& T = Triangles[TID];
		const FVector3f Center = (T.Pos[0] + T.Pos[1] + T.Pos[2]) / 3.0f;
		const FIntVector Cell(
			FMath::Clamp(FMath::FloorToInt((Center.X - MeshBounds.Min.X) / CellSize.X), 0, 7),
			FMath::Clamp(FMath::FloorToInt((Center.Y - MeshBounds.Min.Y) / CellSize.Y), 0, 7),
			FMath::Clamp(FMath::FloorToInt((Center.Z - MeshBounds.Min.Z) / CellSize.Z), 0, 7));

		int32* ChunkIdxPtr = CellToChunk.Find(Cell);
		if (!ChunkIdxPtr)
		{
			const int32 NewChunkIdx = Chunks.AddDefaulted();
			CellToChunk.Add(Cell, NewChunkIdx);
			ChunkIdxPtr = &CellToChunk[Cell];
		}
		FIsrionPaintTriChunk& Chunk = Chunks[*ChunkIdxPtr];
		Chunk.Bounds += T.Pos[0];
		Chunk.Bounds += T.Pos[1];
		Chunk.Bounds += T.Pos[2];
		Chunk.TriIndices.Add(TID);
	}
}

bool FIsrionPaintMeshCache::RaycastMesh(
	const FVector& RayOrigin,
	const FVector& RayDir,
	int32 FilterMaterialSlot,
	FVector& OutHitPos,
	FVector& OutHitNormal,
	FVector2D& OutHitUV,
	int32& OutTriIndex) const
{
	if (Triangles.Num() == 0)
	{
		return false;
	}

	const FVector3f Orig(RayOrigin);
	const FVector3f Dir(RayDir.GetSafeNormal());
	const FVector3f InvDir(
		FMath::Abs(Dir.X) > 1e-6f ? 1.0f / Dir.X : 1e6f,
		FMath::Abs(Dir.Y) > 1e-6f ? 1.0f / Dir.Y : 1e6f,
		FMath::Abs(Dir.Z) > 1e-6f ? 1.0f / Dir.Z : 1e6f);

	float BestT = FLT_MAX;
	float BestU = 0.0f;
	float BestV = 0.0f;
	int32 BestTri = INDEX_NONE;

	for (const FIsrionPaintTriChunk& Chunk : Chunks)
	{
		if (!IsrionCanvasHelpers::RayIntersectsBox(Orig, InvDir, Chunk.Bounds))
		{
			continue;
		}
		for (int32 TID : Chunk.TriIndices)
		{
			const FIsrionPaintTri& Tri = Triangles[TID];
			if (FilterMaterialSlot >= 0 && Tri.MaterialIndex != FilterMaterialSlot)
			{
				continue;
			}
			float T = 0.0f, U = 0.0f, V = 0.0f;
			if (IsrionCanvasHelpers::RayTriangleIntersect(Orig, Dir, Tri.Pos[0], Tri.Pos[1], Tri.Pos[2], T, U, V))
			{
				if (T < BestT)
				{
					BestT = T;
					BestU = U;
					BestV = V;
					BestTri = TID;
				}
			}
		}
	}

	if (BestTri == INDEX_NONE)
	{
		return false;
	}

	const FIsrionPaintTri& HitTri = Triangles[BestTri];
	const float W = 1.0f - BestU - BestV;
	OutHitPos = FVector(HitTri.Pos[0] * W + HitTri.Pos[1] * BestU + HitTri.Pos[2] * BestV);
	FVector3f SmoothNorm = (HitTri.Normal[0] * W + HitTri.Normal[1] * BestU + HitTri.Normal[2] * BestV).GetSafeNormal();
	if (SmoothNorm.IsNearlyZero())
	{
		SmoothNorm = HitTri.FaceNormal;
	}
	// Ensure hit normal matches geometric FaceNormal hemisphere so bSurfaceNormalCheck never rejects the clicked triangle
	if (FVector3f::DotProduct(SmoothNorm, HitTri.FaceNormal) < 0.0f)
	{
		SmoothNorm = HitTri.FaceNormal;
	}
	OutHitNormal = FVector(SmoothNorm);
	const FVector2f UV = HitTri.UV[0] * W + HitTri.UV[1] * BestU + HitTri.UV[2] * BestV;
	OutHitUV = FVector2D(UV.X - FMath::FloorToFloat(UV.X), UV.Y - FMath::FloorToFloat(UV.Y));
	OutTriIndex = BestTri;
	return true;
}

void FIsrionPaintMeshCache::GatherTrianglesInSphere(
	const FVector& Center,
	float RadiusCm,
	int32 FilterMaterialSlot,
	TArray<int32>& OutTriIndices) const
{
	OutTriIndices.Reset();
	const FVector3f C(Center);
	const float R = FMath::Max(0.05f, RadiusCm);
	const FBox3f QueryBox(C - FVector3f(R), C + FVector3f(R));

	for (const FIsrionPaintTriChunk& Chunk : Chunks)
	{
		if (!Chunk.Bounds.Intersect(QueryBox))
		{
			continue;
		}
		for (int32 TID : Chunk.TriIndices)
		{
			const FIsrionPaintTri& Tri = Triangles[TID];
			if (FilterMaterialSlot >= 0 && Tri.MaterialIndex != FilterMaterialSlot)
			{
				continue;
			}
			FBox3f TriBox(ForceInit);
			TriBox += Tri.Pos[0];
			TriBox += Tri.Pos[1];
			TriBox += Tri.Pos[2];
			if (TriBox.Intersect(QueryBox))
			{
				OutTriIndices.Add(TID);
			}
		}
	}
}

// =================================================================================================
// FIsrionTextureCanvas - Material Discovery & Backup
// =================================================================================================

void FIsrionTextureCanvas::DiscoverMaterialSlots(UObject* MeshAsset, TArray<FIsrionMaterialSlotTextures>& OutSlots)
{
	OutSlots.Reset();
	auto InspectSlot = [](int32 SlotIdx, FName SlotName, UMaterialInterface* Mat) -> FIsrionMaterialSlotTextures
	{
		FIsrionMaterialSlotTextures Info;
		Info.SlotIndex = SlotIdx;
		Info.SlotName = SlotName;
		Info.Material = Mat;
		if (!Mat)
		{
			return Info;
		}

		auto IsNonBaseColorUtilityName = [](const FString& LowerName) -> bool
		{
			return LowerName.Contains(TEXT("alpha"))
				|| LowerName.Contains(TEXT("opacity"))
				|| LowerName.Contains(TEXT("mask"))
				|| LowerName.Contains(TEXT("roottip"))
				|| LowerName.Contains(TEXT("root_tip"))
				|| LowerName.Contains(TEXT("_id"))
				|| LowerName.EndsWith(TEXT("id"))
				|| LowerName.Contains(TEXT("flow"))
				|| LowerName.Contains(TEXT("depth"))
				|| LowerName.Contains(TEXT("_ao"))
				|| LowerName.Contains(TEXT("ambientocclusion"))
				|| LowerName.Contains(TEXT("normal"))
				|| LowerName.Contains(TEXT("bump"))
				|| LowerName.Contains(TEXT("roughness"))
				|| LowerName.Contains(TEXT("metallic"))
				|| LowerName.Contains(TEXT("_rm"))
				|| LowerName.Contains(TEXT("_orm"))
				|| LowerName.Contains(TEXT("_arm"))
				|| LowerName.Contains(TEXT("gradient"))
				|| LowerName.Contains(TEXT("noise"));
		};

		// 1. Check MaterialInstance parameters first
		if (const UMaterialInstance* MI = Cast<UMaterialInstance>(Mat))
		{
			for (const FTextureParameterValue& TP : MI->TextureParameterValues)
			{
				UTexture2D* T2D = Cast<UTexture2D>(TP.ParameterValue);
				if (!T2D) { continue; }
				const FString PName = TP.ParameterInfo.Name.ToString().ToLower();
				const FString TName = T2D->GetName().ToLower();
				if ((PName.Contains(TEXT("basecolor")) || PName.Contains(TEXT("albedo")) || PName.Contains(TEXT("diffuse")) || PName.Contains(TEXT("color")))
					&& !IsNonBaseColorUtilityName(TName))
				{
					Info.BaseColorTex = T2D;
					Info.BaseColorParamName = TP.ParameterInfo.Name;
				}
				else if (PName.Contains(TEXT("normal")) || PName.Contains(TEXT("bump")))
				{
					Info.NormalTex = T2D;
					Info.NormalParamName = TP.ParameterInfo.Name;
				}
				else if (PName == TEXT("rm") || PName.Contains(TEXT("rmmap")) || PName.Contains(TEXT("_rm")) || PName.Contains(TEXT("orm")) || PName.Contains(TEXT("arm")) || PName.Contains(TEXT("roughnessmetallic")) || PName.Contains(TEXT("metallicroughness")))
				{
					Info.RMTex = T2D;
					Info.RMParamName = TP.ParameterInfo.Name;
				}
				else if (PName.Contains(TEXT("roughness")))
				{
					Info.RoughnessTex = T2D;
					Info.RoughnessParamName = TP.ParameterInfo.Name;
				}
				else if (PName.Contains(TEXT("metallic")))
				{
					Info.MetallicTex = T2D;
					Info.MetallicParamName = TP.ParameterInfo.Name;
				}
			}
		}

		// 2. Fallback: inspect UMaterial expressions & GetUsedTextures
		TArray<UTexture*> UsedTextures;
		Mat->GetUsedTextures(UsedTextures);
		for (UTexture* UTex : UsedTextures)
		{
			UTexture2D* T2D = Cast<UTexture2D>(UTex);
			if (!T2D) { continue; }
			const FString TName = T2D->GetName().ToLower();
			if (!Info.BaseColorTex.IsValid() && (TName.Contains(TEXT("basecolor")) || TName.Contains(TEXT("albedo")) || TName.Contains(TEXT("diffuse")) || TName.EndsWith(TEXT("_d"))))
			{
				Info.BaseColorTex = T2D;
			}
			else if (!Info.NormalTex.IsValid() && (TName.Contains(TEXT("normal")) || TName.EndsWith(TEXT("_n"))))
			{
				Info.NormalTex = T2D;
			}
			else if (!Info.RMTex.IsValid() && (TName.Contains(TEXT("_rm")) || TName.Contains(TEXT("_orm")) || TName.Contains(TEXT("_arm"))))
			{
				Info.RMTex = T2D;
			}
			else if (!Info.RoughnessTex.IsValid() && TName.Contains(TEXT("roughness")))
			{
				Info.RoughnessTex = T2D;
			}
			else if (!Info.MetallicTex.IsValid() && TName.Contains(TEXT("metallic")))
			{
				Info.MetallicTex = T2D;
			}
		}

		if (!Info.BaseColorTex.IsValid() && UsedTextures.Num() > 0)
		{
			for (UTexture* UTex : UsedTextures)
			{
				if (UTexture2D* T2D = Cast<UTexture2D>(UTex))
				{
					const FString TName = T2D->GetName().ToLower();
					if (T2D != Info.NormalTex.Get() && T2D != Info.RMTex.Get() && !IsNonBaseColorUtilityName(TName))
					{
						Info.BaseColorTex = T2D;
						break;
					}
				}
			}
		}

		// 2b. Detect parametric MaterialInstance (e.g. M_MedievalHair_Master with RootColor/TipColor/HairRoughness & AlphaMask)
		if (!Info.HasEditableTextures())
		{
			if (UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(Mat))
			{
				TArray<FMaterialParameterInfo> VecInfos, ScInfos;
				TArray<FGuid> VecGuids, ScGuids;
				MIC->GetAllVectorParameterInfo(VecInfos, VecGuids);
				MIC->GetAllScalarParameterInfo(ScInfos, ScGuids);
				if (VecInfos.Num() > 0 || ScInfos.Num() > 0)
				{
					Info.bIsParametricMaterial = true;
				}
			}
		}

		// 3. Fallback: check sibling Textures folder matching BaseColor prefix (e.g. Lucia_basecolor_jpg -> Lucia_rm_png)
		if (Info.BaseColorTex.IsValid() && !Info.RMTex.IsValid())
		{
			const FString TexPkgPath = FPackageName::GetLongPackagePath(Info.BaseColorTex->GetOutermost()->GetName());
			FAssetRegistryModule& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
			FARFilter Filter;
			Filter.PackagePaths.Add(FName(*TexPkgPath));
			Filter.ClassPaths.Add(UTexture2D::StaticClass()->GetClassPathName());
			TArray<FAssetData> FoundAssets;
			AR.Get().GetAssets(Filter, FoundAssets);

			FString BasePrefix = Info.BaseColorTex->GetName().ToLower();
			BasePrefix.ReplaceInline(TEXT("basecolor"), TEXT(""));
			BasePrefix.ReplaceInline(TEXT("_jpg"), TEXT(""));
			BasePrefix.ReplaceInline(TEXT("_png"), TEXT(""));

			for (const FAssetData& AD : FoundAssets)
			{
				const FString N = AD.AssetName.ToString().ToLower();
				if (!BasePrefix.IsEmpty() && !N.Contains(BasePrefix)) { continue; }
				if (!Info.RMTex.IsValid() && (N.Contains(TEXT("_rm")) || N.Contains(TEXT("_orm")) || N.Contains(TEXT("_arm"))))
				{
					Info.RMTex = Cast<UTexture2D>(AD.GetAsset());
				}
				else if (!Info.NormalTex.IsValid() && N.Contains(TEXT("normal")))
				{
					Info.NormalTex = Cast<UTexture2D>(AD.GetAsset());
				}
			}
		}
		return Info;
	};

	if (UStaticMesh* SM = Cast<UStaticMesh>(MeshAsset))
	{
		const TArray<FStaticMaterial>& Mats = SM->GetStaticMaterials();
		for (int32 i = 0; i < Mats.Num(); ++i)
		{
			OutSlots.Add(InspectSlot(i, Mats[i].MaterialSlotName, Mats[i].MaterialInterface));
		}
	}
	else if (USkeletalMesh* SKM = Cast<USkeletalMesh>(MeshAsset))
	{
		const TArray<FSkeletalMaterial>& Mats = SKM->GetMaterials();
		for (int32 i = 0; i < Mats.Num(); ++i)
		{
			OutSlots.Add(InspectSlot(i, Mats[i].MaterialSlotName, Mats[i].MaterialInterface));
		}
	}
}

void FIsrionTextureCanvas::Reset()
{
	DetachLivePreviewFromComponent(AttachedPreviewComp.Get());
	DestroyLivePreviewTextures();
	Width = 0;
	Height = 0;
	BaseColorPixels.Reset();
	RMPixels.Reset();
	NormalPixels.Reset();
	BackupBaseColor.Reset();
	BackupRM.Reset();
	BackupNormal.Reset();
	HairMask.Reset();
	UndoStack.Reset();
	RedoStack.Reset();
	bStrokeActive = false;
	bHasUncommittedChanges = false;
	bShowHairMaskOverlay = false;
	bParametricMode = false;
	BackupVectorParams.Reset();
	BackupScalarParams.Reset();
	CurrentVectorParams.Reset();
	CurrentScalarParams.Reset();
}

bool FIsrionTextureCanvas::ReadTextureToBuffer(UTexture2D* Tex, int32 TargetW, int32 TargetH, bool bExpectSRGB, TArray<FColor>& OutPixels)
{
	if (!Tex || !Tex->Source.IsValid())
	{
		return false;
	}
	FImage MipImg;
	if (!Tex->Source.GetMipImage(MipImg, 0))
	{
		return false;
	}
	FImage Converted;
	MipImg.CopyTo(Converted, ERawImageFormat::BGRA8, bExpectSRGB ? EGammaSpace::sRGB : EGammaSpace::Linear);
	if (Converted.SizeX <= 0 || Converted.SizeY <= 0)
	{
		return false;
	}

	const TArrayView64<const FColor> SrcView = Converted.AsBGRA8();
	OutPixels.SetNumUninitialized(TargetW * TargetH);
	if (Converted.SizeX == TargetW && Converted.SizeY == TargetH)
	{
		FMemory::Memcpy(OutPixels.GetData(), SrcView.GetData(), static_cast<SIZE_T>(TargetW) * TargetH * sizeof(FColor));
	}
	else
	{
		// Bilinear resize to match BaseColor resolution
		for (int32 Y = 0; Y < TargetH; ++Y)
		{
			const float V = (Y + 0.5f) / static_cast<float>(TargetH) * Converted.SizeY - 0.5f;
			const int32 Y0 = FMath::Clamp(FMath::FloorToInt(V), 0, Converted.SizeY - 1);
			const int32 Y1 = FMath::Clamp(Y0 + 1, 0, Converted.SizeY - 1);
			const float FY = FMath::Clamp(V - Y0, 0.0f, 1.0f);
			for (int32 X = 0; X < TargetW; ++X)
			{
				const float U = (X + 0.5f) / static_cast<float>(TargetW) * Converted.SizeX - 0.5f;
				const int32 X0 = FMath::Clamp(FMath::FloorToInt(U), 0, Converted.SizeX - 1);
				const int32 X1 = FMath::Clamp(X0 + 1, 0, Converted.SizeX - 1);
				const float FX = FMath::Clamp(U - X0, 0.0f, 1.0f);

				const FColor& C00 = SrcView[static_cast<int64>(Y0) * Converted.SizeX + X0];
				const FColor& C10 = SrcView[static_cast<int64>(Y0) * Converted.SizeX + X1];
				const FColor& C01 = SrcView[static_cast<int64>(Y1) * Converted.SizeX + X0];
				const FColor& C11 = SrcView[static_cast<int64>(Y1) * Converted.SizeX + X1];

				auto LerpByte = [&](uint8 A, uint8 B, uint8 C, uint8 D) -> uint8
				{
					const float Top = FMath::Lerp(static_cast<float>(A), static_cast<float>(B), FX);
					const float Bot = FMath::Lerp(static_cast<float>(C), static_cast<float>(D), FX);
					return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(Top, Bot, FY)), 0, 255));
				};
				OutPixels[Y * TargetW + X] = FColor(
					LerpByte(C00.R, C10.R, C01.R, C11.R),
					LerpByte(C00.G, C10.G, C01.G, C11.G),
					LerpByte(C00.B, C10.B, C01.B, C11.B),
					LerpByte(C00.A, C10.A, C01.A, C11.A));
			}
		}
	}
	return true;
}

bool FIsrionTextureCanvas::WriteBufferToTextureSource(UTexture2D* Tex, const TArray<FColor>& Pixels, bool bIsSRGB)
{
	if (!Tex || Pixels.Num() != Width * Height || Width <= 0 || Height <= 0)
	{
		return false;
	}
	Tex->Modify();
	Tex->SRGB = bIsSRGB;
	Tex->Source.Init(Width, Height, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
	Tex->UpdateResource();
	Tex->MarkPackageDirty();
	return true;
}

bool FIsrionTextureCanvas::LoadSlot(UObject* MeshAsset, const FIsrionMaterialSlotTextures& SlotInfo, FString& OutMessage)
{
	Reset();
	CurrentSlot = SlotInfo;

	UTexture2D* RefTex = SlotInfo.BaseColorTex.Get();
	if (!RefTex) { RefTex = SlotInfo.RMTex.Get(); }
	if (!RefTex) { RefTex = SlotInfo.NormalTex.Get(); }
	if (!RefTex || !RefTex->Source.IsValid())
	{
		if (UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(SlotInfo.Material.Get()))
		{
			TArray<FMaterialParameterInfo> VecInfos, ScInfos;
			TArray<FGuid> VecGuids, ScGuids;
			MIC->GetAllVectorParameterInfo(VecInfos, VecGuids);
			MIC->GetAllScalarParameterInfo(ScInfos, ScGuids);
			for (const FMaterialParameterInfo& VI : VecInfos)
			{
				FLinearColor Val = FLinearColor::Black;
				if (MIC->GetVectorParameterValue(FHashedMaterialParameterInfo(VI.Name), Val))
				{
					BackupVectorParams.Add(VI.Name, Val);
					CurrentVectorParams.Add(VI.Name, Val);
				}
			}
			for (const FMaterialParameterInfo& SI : ScInfos)
			{
				float Val = 0.0f;
				if (MIC->GetScalarParameterValue(FHashedMaterialParameterInfo(SI.Name), Val))
				{
					BackupScalarParams.Add(SI.Name, Val);
					CurrentScalarParams.Add(SI.Name, Val);
				}
			}
			if (CurrentVectorParams.Num() > 0 || CurrentScalarParams.Num() > 0)
			{
				bParametricMode = true;
				bHasUncommittedChanges = false;
				OutMessage = FString::Printf(
					TEXT("Слот [%s]: параметрический шейдер волос (%d цв., %d скал. параметров — альфа-маска защищена). Меняйте цвет и блеск во вкладке «Волосы»."),
					*SlotInfo.SlotName.ToString(), CurrentVectorParams.Num(), CurrentScalarParams.Num());
				return true;
			}
		}
		OutMessage = TEXT("В выбранном слоте материала не найдено редактируемых 2D-текстур или параметров.");
		return false;
	}

	Width = FMath::Clamp(RefTex->Source.GetSizeX(), 64, 4096);
	Height = FMath::Clamp(RefTex->Source.GetSizeY(), 64, 4096);

	const int32 Total = Width * Height;
	BaseColorPixels.Init(FColor(128, 128, 128, 255), Total);
	RMPixels.Init(FColor(255, 160, 0, 255), Total);     // R=AO(255), G=Roughness(160 ~ 0.63), B=Metallic(0)
	NormalPixels.Init(FColor(128, 128, 255, 255), Total);
	HairMask.Init(0, Total);

	if (SlotInfo.BaseColorTex.IsValid())
	{
		ReadTextureToBuffer(SlotInfo.BaseColorTex.Get(), Width, Height, SlotInfo.BaseColorTex->SRGB, BaseColorPixels);
	}
	if (SlotInfo.RMTex.IsValid())
	{
		ReadTextureToBuffer(SlotInfo.RMTex.Get(), Width, Height, false, RMPixels);
	}
	else
	{
		if (SlotInfo.RoughnessTex.IsValid())
		{
			TArray<FColor> RoughBuf;
			if (ReadTextureToBuffer(SlotInfo.RoughnessTex.Get(), Width, Height, false, RoughBuf))
			{
				for (int32 i = 0; i < Total; ++i) { RMPixels[i].G = RoughBuf[i].G; }
			}
		}
		if (SlotInfo.MetallicTex.IsValid())
		{
			TArray<FColor> MetBuf;
			if (ReadTextureToBuffer(SlotInfo.MetallicTex.Get(), Width, Height, false, MetBuf))
			{
				for (int32 i = 0; i < Total; ++i) { RMPixels[i].B = MetBuf[i].B; }
			}
		}
	}
	if (SlotInfo.NormalTex.IsValid())
	{
		ReadTextureToBuffer(SlotInfo.NormalTex.Get(), Width, Height, false, NormalPixels);
	}

	BackupBaseColor = BaseColorPixels;
	BackupRM = RMPixels;
	BackupNormal = NormalPixels;
	bHasUncommittedChanges = false;
	bShowHairMaskOverlay = false;

	CreateLivePreviewTextures();

	OutMessage = FString::Printf(TEXT("Слот [%s] загружен: %dx%d (BaseColor=%s, RM=%s, Normal=%s)"),
		*SlotInfo.SlotName.ToString(), Width, Height,
		SlotInfo.BaseColorTex.IsValid() ? *SlotInfo.BaseColorTex->GetName() : TEXT("нет"),
		SlotInfo.RMTex.IsValid() ? *SlotInfo.RMTex->GetName() : TEXT("нет"),
		SlotInfo.NormalTex.IsValid() ? *SlotInfo.NormalTex->GetName() : TEXT("нет"));
	return true;
}

static FString GetBackupJsonPath(UObject* MeshAsset)
{
	const FString SafeName = MeshAsset ? MeshAsset->GetName() : TEXT("Mesh");
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("IsrionMeshPaint"), SafeName + TEXT("_backup.json"));
}

bool FIsrionTextureCanvas::HasBackupOnDisk(UObject* MeshAsset) const
{
	return FPaths::FileExists(GetBackupJsonPath(MeshAsset));
}

UTexture2D* FIsrionTextureCanvas::DuplicateTextureAsset(UTexture2D* SourceTex, const FString& DestPkgPath, const FString& DestName)
{
	if (!SourceTex)
	{
		return nullptr;
	}
	const FString UniqueName = IsrionCanvasHelpers::ResolveUniqueAssetName(DestPkgPath, DestName);
	UPackage* Pkg = CreatePackage(*FPaths::Combine(DestPkgPath, UniqueName));
	if (!Pkg)
	{
		return nullptr;
	}
	UTexture2D* CopyTex = DuplicateObject<UTexture2D>(SourceTex, Pkg, *UniqueName);
	if (CopyTex)
	{
		CopyTex->SetFlags(RF_Public | RF_Standalone);
		IsrionCanvasHelpers::SavePackageToDisk(Pkg, CopyTex);
	}
	return CopyTex;
}

void FIsrionTextureCanvas::RebindMaterialTextures(
	UMaterialInterface* Mat,
	const FIsrionMaterialSlotTextures& OldSlot,
	UTexture2D* NewBC,
	UTexture2D* NewRM,
	UTexture2D* NewNorm)
{
	if (!Mat)
	{
		return;
	}
	if (UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(Mat))
	{
		if (NewBC && OldSlot.BaseColorParamName != NAME_None)
		{
			MIC->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(OldSlot.BaseColorParamName), NewBC);
		}
		if (NewRM && OldSlot.RMParamName != NAME_None)
		{
			MIC->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(OldSlot.RMParamName), NewRM);
		}
		if (NewNorm && OldSlot.NormalParamName != NAME_None)
		{
			MIC->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(OldSlot.NormalParamName), NewNorm);
		}
		MIC->PostEditChange();
		MIC->MarkPackageDirty();
	}
	else if (UMaterial* BaseMat = Cast<UMaterial>(Mat))
	{
		for (UMaterialExpression* Expr : BaseMat->GetExpressions())
		{
			if (UMaterialExpressionTextureSample* TexExpr = Cast<UMaterialExpressionTextureSample>(Expr))
			{
				if (NewBC && TexExpr->Texture == OldSlot.BaseColorTex.Get())
				{
					TexExpr->Texture = NewBC;
				}
				else if (NewRM && TexExpr->Texture == OldSlot.RMTex.Get())
				{
					TexExpr->Texture = NewRM;
				}
				else if (NewNorm && TexExpr->Texture == OldSlot.NormalTex.Get())
				{
					TexExpr->Texture = NewNorm;
				}
			}
		}
		BaseMat->PreEditChange(nullptr);
		BaseMat->PostEditChange();
		BaseMat->MarkPackageDirty();
	}
}

UMaterialInterface* FIsrionTextureCanvas::DuplicateAndRebindMaterial(
	UMaterialInterface* SourceMat,
	const FString& DestPkgPath,
	const FString& DestName,
	const FIsrionMaterialSlotTextures& OldSlot,
	UTexture2D* NewBC,
	UTexture2D* NewRM,
	UTexture2D* NewNorm)
{
	if (!SourceMat)
	{
		return nullptr;
	}
	const FString UniqueName = IsrionCanvasHelpers::ResolveUniqueAssetName(DestPkgPath, DestName);
	UPackage* Pkg = CreatePackage(*FPaths::Combine(DestPkgPath, UniqueName));
	if (!Pkg)
	{
		return nullptr;
	}
	UMaterialInterface* CopyMat = DuplicateObject<UMaterialInterface>(SourceMat, Pkg, *UniqueName);
	if (CopyMat)
	{
		CopyMat->SetFlags(RF_Public | RF_Standalone);
		RebindMaterialTextures(CopyMat, OldSlot, NewBC, NewRM, NewNorm);
		IsrionCanvasHelpers::SavePackageToDisk(Pkg, CopyMat);
	}
	return CopyMat;
}

bool FIsrionTextureCanvas::CreateBackup(UObject* MeshAsset, FString& OutMessage)
{
	if (!MeshAsset || !IsLoaded())
	{
		OutMessage = TEXT("Слот текстур не загружен.");
		return false;
	}

	const FString MeshPkgPath = FPackageName::GetLongPackagePath(MeshAsset->GetOutermost()->GetName());
	const FString BackupPkgPath = FPaths::Combine(MeshPkgPath, TEXT("PaintBackup"));

	TSharedRef<FJsonObject> RootJson = MakeShared<FJsonObject>();
	RootJson->SetStringField(TEXT("MeshAsset"), MeshAsset->GetPathName());
	RootJson->SetNumberField(TEXT("SlotIndex"), CurrentSlot.SlotIndex);
	if (CurrentSlot.Material.IsValid())
	{
		RootJson->SetStringField(TEXT("OrigMaterial"), CurrentSlot.Material->GetPathName());
		UMaterialInterface* BackupMat = DuplicateAndRebindMaterial(
			CurrentSlot.Material.Get(),
			BackupPkgPath,
			CurrentSlot.Material->GetName() + TEXT("_Backup"),
			CurrentSlot, nullptr, nullptr, nullptr);
		if (BackupMat)
		{
			RootJson->SetStringField(TEXT("BackupMaterial"), BackupMat->GetPathName());
		}
	}

	auto BackupTex = [&](UTexture2D* SrcTex, const FString& JsonOrigKey, const FString& JsonBakKey)
	{
		if (!SrcTex) { return; }
		RootJson->SetStringField(JsonOrigKey, SrcTex->GetPathName());
		if (UTexture2D* Bak = DuplicateTextureAsset(SrcTex, BackupPkgPath, SrcTex->GetName() + TEXT("_Backup")))
		{
			RootJson->SetStringField(JsonBakKey, Bak->GetPathName());
		}
	};
	BackupTex(CurrentSlot.BaseColorTex.Get(), TEXT("OrigBaseColor"), TEXT("BackupBaseColor"));
	BackupTex(CurrentSlot.RMTex.Get(),        TEXT("OrigRM"),        TEXT("BackupRM"));
	BackupTex(CurrentSlot.NormalTex.Get(),    TEXT("OrigNormal"),    TEXT("BackupNormal"));

	// Refresh in-memory backup snapshots too
	BackupBaseColor = BaseColorPixels;
	BackupRM = RMPixels;
	BackupNormal = NormalPixels;

	FString JsonStr;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonStr);
	FJsonSerializer::Serialize(RootJson, Writer);
	const FString JsonPath = GetBackupJsonPath(MeshAsset);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(JsonPath), true);
	FFileHelper::SaveStringToFile(JsonStr, *JsonPath);

	OutMessage = FString::Printf(TEXT("Бэкап материала и текстур сохранён в %s"), *BackupPkgPath);
	return true;
}

bool FIsrionTextureCanvas::RestoreFromBackup(UObject* MeshAsset, FString& OutMessage)
{
	if (!MeshAsset)
	{
		OutMessage = TEXT("Не задан меш.");
		return false;
	}
	const FString JsonPath = GetBackupJsonPath(MeshAsset);
	FString JsonStr;
	if (!FFileHelper::LoadFileToString(JsonStr, *JsonPath))
	{
		// Fallback: restore from in-memory backup buffers
		if (BackupBaseColor.Num() == BaseColorPixels.Num() && IsLoaded())
		{
			BaseColorPixels = BackupBaseColor;
			RMPixels = BackupRM;
			NormalPixels = BackupNormal;
			PushFullBuffersToGPU();
			OutMessage = TEXT("Восстановлено из резервного буфера сессии.");
			return true;
		}
		OutMessage = TEXT("Файл бэкапа на диске не найден. Сначала нажмите «Бэкап».");
		return false;
	}

	TSharedPtr<FJsonObject> RootJson;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
	if (!FJsonSerializer::Deserialize(Reader, RootJson) || !RootJson.IsValid())
	{
		OutMessage = TEXT("Не удалось прочитать JSON-манифест бэкапа.");
		return false;
	}

	auto RestoreTexPixels = [&](const FString& BakKey, TArray<FColor>& DstBuf, UTexture2D* LiveTex, bool bSRGB)
	{
		FString BakPath;
		if (RootJson->TryGetStringField(BakKey, BakPath))
		{
			if (UTexture2D* BakTex = LoadObject<UTexture2D>(nullptr, *BakPath))
			{
				if (ReadTextureToBuffer(BakTex, Width, Height, bSRGB, DstBuf) && LiveTex)
				{
					WriteBufferToTextureSource(LiveTex, DstBuf, bSRGB);
					IsrionCanvasHelpers::SavePackageToDisk(LiveTex->GetOutermost(), LiveTex);
				}
			}
		}
	};

	RestoreTexPixels(TEXT("BackupBaseColor"), BaseColorPixels, CurrentSlot.BaseColorTex.Get(), true);
	RestoreTexPixels(TEXT("BackupRM"),        RMPixels,        CurrentSlot.RMTex.Get(),        false);
	RestoreTexPixels(TEXT("BackupNormal"),    NormalPixels,    CurrentSlot.NormalTex.Get(),    false);

	FString OrigMatPath;
	if (RootJson->TryGetStringField(TEXT("OrigMaterial"), OrigMatPath))
	{
		if (UMaterialInterface* OrigMat = LoadObject<UMaterialInterface>(nullptr, *OrigMatPath))
		{
			if (UStaticMesh* SM = Cast<UStaticMesh>(MeshAsset))
			{
				if (SM->GetStaticMaterials().IsValidIndex(CurrentSlot.SlotIndex))
				{
					SM->Modify();
					SM->GetStaticMaterials()[CurrentSlot.SlotIndex].MaterialInterface = OrigMat;
					SM->PostEditChange();
					IsrionCanvasHelpers::SavePackageToDisk(SM->GetOutermost(), SM);
				}
			}
			else if (USkeletalMesh* SKM = Cast<USkeletalMesh>(MeshAsset))
			{
				if (SKM->GetMaterials().IsValidIndex(CurrentSlot.SlotIndex))
				{
					SKM->Modify();
					SKM->GetMaterials()[CurrentSlot.SlotIndex].MaterialInterface = OrigMat;
					SKM->PostEditChange();
					IsrionCanvasHelpers::SavePackageToDisk(SKM->GetOutermost(), SKM);
				}
			}
			CurrentSlot.Material = OrigMat;
		}
	}

	BackupBaseColor = BaseColorPixels;
	BackupRM = RMPixels;
	BackupNormal = NormalPixels;
	PushFullBuffersToGPU();
	OutMessage = TEXT("Оригинальные текстуры и материал полностью восстановлены из бэкапа.");
	return true;
}

bool FIsrionTextureCanvas::CreateWorkingCopy(UObject* MeshAsset, int32 SlotIndex, FString& OutMessage)
{
	if (!MeshAsset || !IsLoaded())
	{
		OutMessage = TEXT("Слот текстур не загружен.");
		return false;
	}

	const FString MeshPkgPath = FPackageName::GetLongPackagePath(MeshAsset->GetOutermost()->GetName());
	const FString TexPkgPath = FPaths::Combine(MeshPkgPath, TEXT("PaintedTextures"));
	const FString Prefix = MeshAsset->GetName();

	UTexture2D* NewBC = CurrentSlot.BaseColorTex.IsValid()
		? DuplicateTextureAsset(CurrentSlot.BaseColorTex.Get(), TexPkgPath, Prefix + TEXT("_BaseColor_Painted"))
		: nullptr;
	UTexture2D* NewRM = CurrentSlot.RMTex.IsValid()
		? DuplicateTextureAsset(CurrentSlot.RMTex.Get(), TexPkgPath, Prefix + TEXT("_RM_Painted"))
		: nullptr;
	UTexture2D* NewNorm = CurrentSlot.NormalTex.IsValid()
		? DuplicateTextureAsset(CurrentSlot.NormalTex.Get(), TexPkgPath, Prefix + TEXT("_Normal_Painted"))
		: nullptr;

	UMaterialInterface* NewMat = CurrentSlot.Material.IsValid()
		? DuplicateAndRebindMaterial(CurrentSlot.Material.Get(), TexPkgPath, TEXT("MI_") + Prefix + TEXT("_Painted"), CurrentSlot, NewBC, NewRM, NewNorm)
		: nullptr;

	if (NewBC) { CurrentSlot.BaseColorTex = NewBC; }
	if (NewRM) { CurrentSlot.RMTex = NewRM; }
	if (NewNorm) { CurrentSlot.NormalTex = NewNorm; }
	if (NewMat)
	{
		CurrentSlot.Material = NewMat;
		if (UStaticMesh* SM = Cast<UStaticMesh>(MeshAsset))
		{
			if (SM->GetStaticMaterials().IsValidIndex(SlotIndex))
			{
				SM->Modify();
				SM->GetStaticMaterials()[SlotIndex].MaterialInterface = NewMat;
				SM->PostEditChange();
				IsrionCanvasHelpers::SavePackageToDisk(SM->GetOutermost(), SM);
			}
		}
		else if (USkeletalMesh* SKM = Cast<USkeletalMesh>(MeshAsset))
		{
			if (SKM->GetMaterials().IsValidIndex(SlotIndex))
			{
				SKM->Modify();
				SKM->GetMaterials()[SlotIndex].MaterialInterface = NewMat;
				SKM->PostEditChange();
				IsrionCanvasHelpers::SavePackageToDisk(SKM->GetOutermost(), SKM);
			}
		}
	}

	PushFullBuffersToGPU();
	OutMessage = FString::Printf(TEXT("Создана рабочая копия материала и текстур в %s (оригиналы не тронуты)."), *TexPkgPath);
	return true;
}

// =================================================================================================
// FIsrionTextureCanvas - Live Transient GPU Preview, Commit & Undo/Redo
// =================================================================================================

void FIsrionTextureCanvas::DestroyLivePreviewTextures()
{
	LivePreviewMIDs.Reset();
	AttachedSlotIndices.Reset();
	AttachedNormalParamNames.Reset();
	SharedBaseColorSlots.Reset();
	bLiveNormalBound = false;
	LiveBaseColorTex.Reset();
	LiveRMTex.Reset();
	LiveNormalTex.Reset();
}

void FIsrionTextureCanvas::CreateLivePreviewTextures()
{
	DestroyLivePreviewTextures();
	if (Width <= 0 || Height <= 0)
	{
		return;
	}

	auto MakeLiveTex = [&](const TArray<FColor>& Pixels, bool bSRGB) -> TStrongObjectPtr<UTexture2D>
	{
		if (Pixels.Num() != Width * Height)
		{
			return nullptr;
		}
		UTexture2D* Tex = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
		if (!Tex)
		{
			return nullptr;
		}
		Tex->SRGB = bSRGB;
		Tex->NeverStream = true;
		Tex->Filter = TF_Bilinear;
		Tex->AddressX = TA_Wrap;
		Tex->AddressY = TA_Wrap;
		Tex->MipGenSettings = TMGS_NoMipmaps;
		Tex->CompressionSettings = TC_VectorDisplacementmap;
		if (FTexturePlatformData* PD = Tex->GetPlatformData())
		{
			if (PD->Mips.Num() > 0)
			{
				if (void* MipData = PD->Mips[0].BulkData.Lock(LOCK_READ_WRITE))
				{
					FMemory::Memcpy(MipData, Pixels.GetData(), static_cast<SIZE_T>(Width) * Height * sizeof(FColor));
					PD->Mips[0].BulkData.Unlock();
				}
			}
		}
		Tex->UpdateResource();
		return TStrongObjectPtr<UTexture2D>(Tex);
	};

	LiveBaseColorTex = MakeLiveTex(BaseColorPixels, true);
	LiveRMTex = MakeLiveTex(RMPixels, false);
	LiveNormalTex = MakeLiveTex(NormalPixels, false);
}

UMaterial* FIsrionTextureCanvas::GetOrCreatePreviewMasterMaterial()
{
	const FString MasterPkgPath = TEXT("/Game/IsrionMeshPaint/Materials/M_IsrionPaintPreview");
	UTexture2D* DefaultColorTex = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	UTexture2D* DefaultNormalTex = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultNormal.DefaultNormal"));
	if (!DefaultNormalTex) { DefaultNormalTex = DefaultColorTex; }

	UMaterial* MasterMat = LoadObject<UMaterial>(nullptr, *(MasterPkgPath + TEXT(".M_IsrionPaintPreview")));
	if (MasterMat)
	{
		// Repair if any TextureSampleParameter2D is missing a default texture
		bool bRepaired = false;
		for (UMaterialExpression* Expr : MasterMat->GetExpressions())
		{
			if (UMaterialExpressionTextureSampleParameter2D* TP = Cast<UMaterialExpressionTextureSampleParameter2D>(Expr))
			{
				if (!TP->Texture)
				{
					TP->Texture = (TP->SamplerType == SAMPLERTYPE_Normal) ? DefaultNormalTex : DefaultColorTex;
					bRepaired = true;
				}
			}
		}
		if (bRepaired)
		{
			MasterMat->PreEditChange(nullptr);
			MasterMat->PostEditChange();
			IsrionCanvasHelpers::SavePackageToDisk(MasterMat->GetOutermost(), MasterMat);
		}
		return MasterMat;
	}

	UPackage* MasterPkg = CreatePackage(*MasterPkgPath);
	UMaterialFactoryNew* MatFactory = NewObject<UMaterialFactoryNew>();
	MasterMat = Cast<UMaterial>(MatFactory->FactoryCreateNew(
		UMaterial::StaticClass(), MasterPkg, TEXT("M_IsrionPaintPreview"),
		RF_Public | RF_Standalone, nullptr, GWarn));
	if (!MasterMat)
	{
		return nullptr;
	}

	bool bNeedsUsageRecompile = false;
	MasterMat->SetMaterialUsage(bNeedsUsageRecompile, MATUSAGE_SkeletalMesh);

	auto MakeTexParam = [&](FName ParamName, EMaterialSamplerType SamplerType, UTexture2D* DefaultTex, int32 PosY) -> UMaterialExpressionTextureSampleParameter2D*
	{
		UMaterialExpressionTextureSampleParameter2D* Expr = NewObject<UMaterialExpressionTextureSampleParameter2D>(MasterMat);
		Expr->ParameterName = ParamName;
		Expr->SamplerType = SamplerType;
		Expr->Texture = DefaultTex;
		Expr->MaterialExpressionEditorX = -520;
		Expr->MaterialExpressionEditorY = PosY;
		MasterMat->GetExpressionCollection().AddExpression(Expr);
		return Expr;
	};

	UMaterialExpressionTextureSampleParameter2D* BCExpr = MakeTexParam(TEXT("BaseColorMap"), SAMPLERTYPE_Color, DefaultColorTex, -200);
	UMaterialExpressionTextureSampleParameter2D* RMExpr = MakeTexParam(TEXT("RMMap"), SAMPLERTYPE_LinearColor, DefaultColorTex, 60);
	UMaterialExpressionTextureSampleParameter2D* NormExpr = MakeTexParam(TEXT("NormalMap"), SAMPLERTYPE_Normal, DefaultNormalTex, 320);

	UMaterialEditorOnlyData* EdData = MasterMat->GetEditorOnlyData();
	EdData->BaseColor.Connect(0, BCExpr);
	EdData->AmbientOcclusion.Connect(1, RMExpr); // Red = AO
	EdData->Roughness.Connect(2, RMExpr);        // Green = Roughness
	EdData->Metallic.Connect(3, RMExpr);         // Blue = Metallic
	EdData->Normal.Connect(0, NormExpr);

	MasterMat->PreEditChange(nullptr);
	MasterMat->PostEditChange();
	IsrionCanvasHelpers::SavePackageToDisk(MasterPkg, MasterMat);
	return MasterMat;
}

void FIsrionTextureCanvas::BindLiveNormalOnActiveMIDs()
{
	if (bLiveNormalBound || !LiveNormalTex.IsValid())
	{
		return;
	}
	for (int32 i = 0; i < LivePreviewMIDs.Num(); ++i)
	{
		if (UMaterialInstanceDynamic* MID = LivePreviewMIDs[i].Get())
		{
			const FName NormParam = AttachedNormalParamNames.IsValidIndex(i) ? AttachedNormalParamNames[i] : NAME_None;
			if (NormParam != NAME_None)
			{
				MID->SetTextureParameterValue(NormParam, LiveNormalTex.Get());
			}
		}
	}
	bLiveNormalBound = true;
}

void FIsrionTextureCanvas::AttachLivePreviewToComponent(UMeshComponent* PreviewComp, const TArray<FIsrionMaterialSlotTextures>& AllSlots)
{
	DetachLivePreviewFromComponent(AttachedPreviewComp.Get());
	if (!PreviewComp || !IsLoaded())
	{
		return;
	}

	if (bParametricMode)
	{
		UMaterialInterface* OrigMat = CurrentSlot.Material.Get();
		if (!OrigMat)
		{
			return;
		}
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(OrigMat, GetTransientPackage());
		if (!MID)
		{
			return;
		}
		for (const TPair<FName, FLinearColor>& Pair : CurrentVectorParams)
		{
			MID->SetVectorParameterValue(Pair.Key, Pair.Value);
		}
		for (const TPair<FName, float>& Pair : CurrentScalarParams)
		{
			MID->SetScalarParameterValue(Pair.Key, Pair.Value);
		}
		SharedBaseColorSlots.Reset();
		SharedBaseColorSlots.Add(CurrentSlot.SlotIndex);
		LivePreviewMIDs.Add(TStrongObjectPtr<UMaterialInstanceDynamic>(MID));
		AttachedSlotIndices.Add(CurrentSlot.SlotIndex);
		AttachedNormalParamNames.Add(NAME_None);
		PreviewComp->SetMaterial(CurrentSlot.SlotIndex, MID);
		AttachedPreviewComp = PreviewComp;
		PreviewComp->MarkRenderStateDirty();
		return;
	}

	if (!LiveBaseColorTex.IsValid())
	{
		return;
	}

	SharedBaseColorSlots.Reset();
	SharedBaseColorSlots.Add(CurrentSlot.SlotIndex);

	// Collect CurrentSlot plus any sibling slot sharing the exact same BaseColorTex (e.g. Lucia Body Slot 0 + DressCloth Slot 3)
	TArray<FIsrionMaterialSlotTextures> SlotsToBind;
	SlotsToBind.Add(CurrentSlot);
	for (const FIsrionMaterialSlotTextures& Other : AllSlots)
	{
		if (Other.SlotIndex != CurrentSlot.SlotIndex
			&& CurrentSlot.BaseColorTex.IsValid()
			&& Other.BaseColorTex.Get() == CurrentSlot.BaseColorTex.Get())
		{
			SlotsToBind.Add(Other);
			SharedBaseColorSlots.Add(Other.SlotIndex);
		}
	}

	bLiveNormalBound = false;
	for (const FIsrionMaterialSlotTextures& Slot : SlotsToBind)
	{
		UMaterialInterface* BaseMatForMID = nullptr;
		const bool bUseOriginalMI =
			Slot.Material.IsValid() &&
			Slot.Material->IsA<UMaterialInstance>() &&
			Slot.BaseColorParamName != NAME_None;

		if (bUseOriginalMI)
		{
			BaseMatForMID = Slot.Material.Get();
		}
		else
		{
			// Never replace a Masked/Translucent shader (e.g. Hair Cards / Eyelashes) with the opaque preview master!
			if (Slot.Material.IsValid() && Slot.Material->GetBlendMode() != BLEND_Opaque)
			{
				continue;
			}
			BaseMatForMID = GetOrCreatePreviewMasterMaterial();
		}

		if (!BaseMatForMID)
		{
			continue;
		}

		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMatForMID, GetTransientPackage());
		if (!MID)
		{
			continue;
		}

		FName NormParamName = NAME_None;
		if (bUseOriginalMI)
		{
			if (Slot.BaseColorParamName != NAME_None && LiveBaseColorTex.IsValid())
			{
				MID->SetTextureParameterValue(Slot.BaseColorParamName, LiveBaseColorTex.Get());
			}
			const FName EffectiveRMParam = (Slot.RMParamName != NAME_None) ? Slot.RMParamName : Slot.RoughnessParamName;
			if (EffectiveRMParam != NAME_None && LiveRMTex.IsValid())
			{
				MID->SetTextureParameterValue(EffectiveRMParam, LiveRMTex.Get());
			}
			// Keep original BC5 normal map untouched until normals are actually edited (HairStudio / HairStrandBrush)
			NormParamName = Slot.NormalParamName;
		}
		else
		{
			if (LiveBaseColorTex.IsValid()) { MID->SetTextureParameterValue(TEXT("BaseColorMap"), LiveBaseColorTex.Get()); }
			if (LiveRMTex.IsValid())        { MID->SetTextureParameterValue(TEXT("RMMap"), LiveRMTex.Get()); }
			if (LiveNormalTex.IsValid())    { MID->SetTextureParameterValue(TEXT("NormalMap"), LiveNormalTex.Get()); }
			NormParamName = TEXT("NormalMap");
		}

		LivePreviewMIDs.Add(TStrongObjectPtr<UMaterialInstanceDynamic>(MID));
		AttachedSlotIndices.Add(Slot.SlotIndex);
		AttachedNormalParamNames.Add(NormParamName);
		PreviewComp->SetMaterial(Slot.SlotIndex, MID);
	}

	AttachedPreviewComp = PreviewComp;
	PreviewComp->MarkRenderStateDirty();
}

void FIsrionTextureCanvas::DetachLivePreviewFromComponent(UMeshComponent* PreviewComp)
{
	UMeshComponent* Comp = PreviewComp ? PreviewComp : AttachedPreviewComp.Get();
	if (Comp)
	{
		for (int32 SlotIdx : AttachedSlotIndices)
		{
			if (SlotIdx != INDEX_NONE)
			{
				Comp->SetMaterial(SlotIdx, nullptr);
			}
		}
		if (AttachedSlotIndices.Num() > 0)
		{
			Comp->MarkRenderStateDirty();
		}
	}
	AttachedPreviewComp.Reset();
	AttachedSlotIndices.Reset();
	AttachedNormalParamNames.Reset();
	LivePreviewMIDs.Reset();
	bLiveNormalBound = false;
}

void FIsrionTextureCanvas::SetShowHairMaskOverlay(bool bShow)
{
	if (bShowHairMaskOverlay != bShow)
	{
		bShowHairMaskOverlay = bShow;
		PushFullBuffersToGPU();
	}
}

void FIsrionTextureCanvas::ExpandDirtyRect(FIntRect& Rect, int32 X, int32 Y) const
{
	if (Rect.Width() <= 0 || Rect.Height() <= 0)
	{
		Rect = FIntRect(X, Y, X + 1, Y + 1);
	}
	else
	{
		Rect.Min.X = FMath::Min(Rect.Min.X, X);
		Rect.Min.Y = FMath::Min(Rect.Min.Y, Y);
		Rect.Max.X = FMath::Max(Rect.Max.X, X + 1);
		Rect.Max.Y = FMath::Max(Rect.Max.Y, Y + 1);
	}
}

void FIsrionTextureCanvas::PushDirtyRectToGPU(const FIntRect& RawRect)
{
	if (!HasTextureBuffers() || RawRect.Width() <= 0 || RawRect.Height() <= 0)
	{
		return;
	}
	const FIntRect Rect(
		FMath::Clamp(RawRect.Min.X, 0, Width - 1),
		FMath::Clamp(RawRect.Min.Y, 0, Height - 1),
		FMath::Clamp(RawRect.Max.X, 1, Width),
		FMath::Clamp(RawRect.Max.Y, 1, Height));

	const int32 RW = Rect.Width();
	const int32 RH = Rect.Height();
	if (RW <= 0 || RH <= 0)
	{
		return;
	}

	auto UploadLiveRegion = [&](UTexture2D* Tex, const TArray<FColor>& Buffer, bool bOverlayMask)
	{
		if (!Tex || Buffer.Num() != Width * Height)
		{
			return;
		}
		if (Tex->GetPixelFormat() != PF_B8G8R8A8)
		{
			return;
		}
		FTextureResource* Res = Tex->GetResource();
		if (!Res || static_cast<int32>(Res->GetSizeX()) != Width || static_cast<int32>(Res->GetSizeY()) != Height)
		{
			return;
		}
		const int32 Pitch = RW * sizeof(FColor);
		uint8* Bytes = static_cast<uint8*>(FMemory::Malloc(static_cast<SIZE_T>(Pitch) * RH));
		for (int32 Row = 0; Row < RH; ++Row)
		{
			const int32 SrcIdx = (Rect.Min.Y + Row) * Width + Rect.Min.X;
			FColor* DstRow = reinterpret_cast<FColor*>(Bytes + Row * Pitch);
			if (bOverlayMask && bShowHairMaskOverlay && HairMask.Num() == Width * Height)
			{
				for (int32 Col = 0; Col < RW; ++Col)
				{
					FColor C = Buffer[SrcIdx + Col];
					if (HairMask[SrcIdx + Col] > 127)
					{
						// Vivid translucent magenta mask overlay (live preview only!)
						C.R = static_cast<uint8>((static_cast<int32>(C.R) * 45 + 255 * 55) / 100);
						C.G = static_cast<uint8>((static_cast<int32>(C.G) * 45 + 35 * 55) / 100);
						C.B = static_cast<uint8>((static_cast<int32>(C.B) * 45 + 210 * 55) / 100);
					}
					DstRow[Col] = C;
				}
			}
			else
			{
				FMemory::Memcpy(DstRow, &Buffer[SrcIdx], Pitch);
			}
		}
		FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(Rect.Min.X, Rect.Min.Y, 0, 0, RW, RH);
		Tex->UpdateTextureRegions(
			0, 1, Region, Pitch, sizeof(FColor), Bytes,
			[](uint8* Data, const FUpdateTextureRegion2D* R)
			{
				FMemory::Free(Data);
				delete R;
			});
	};

	UploadLiveRegion(LiveBaseColorTex.Get(), BaseColorPixels, true);
	UploadLiveRegion(LiveRMTex.Get(), RMPixels, false);
	if (bLiveNormalBound)
	{
		UploadLiveRegion(LiveNormalTex.Get(), NormalPixels, false);
	}
}

void FIsrionTextureCanvas::PushFullBuffersToGPU()
{
	if (!HasTextureBuffers())
	{
		return;
	}
	if (!LiveBaseColorTex.IsValid())
	{
		CreateLivePreviewTextures();
	}
	PushDirtyRectToGPU(FIntRect(0, 0, Width, Height));
}

bool FIsrionTextureCanvas::CommitBuffersToSourceTextures(bool bSavePackages, FString& OutMessage)
{
	if (!IsLoaded())
	{
		OutMessage = TEXT("Нет загруженного холста.");
		return false;
	}

	if (bParametricMode)
	{
		UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(CurrentSlot.Material.Get());
		if (!MIC)
		{
			OutMessage = TEXT("Материал слота недоступен для сохранения.");
			return false;
		}
		MIC->Modify();
		for (const TPair<FName, FLinearColor>& Pair : CurrentVectorParams)
		{
			MIC->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(Pair.Key), Pair.Value);
		}
		for (const TPair<FName, float>& Pair : CurrentScalarParams)
		{
			MIC->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Pair.Key), Pair.Value);
		}
		MIC->PostEditChange();
		MIC->MarkPackageDirty();
		if (bSavePackages)
		{
			IsrionCanvasHelpers::SavePackageToDisk(MIC->GetOutermost(), MIC);
		}
		bHasUncommittedChanges = false;
		OutMessage = FString::Printf(TEXT("Параметры материала [%s] сохранены (альфа-маска не затронута)."), *MIC->GetName());
		return true;
	}

	int32 Updated = 0;
	auto CommitTex = [&](UTexture2D* Tex, const TArray<FColor>& Buf, bool bSRGB)
	{
		if (Tex && WriteBufferToTextureSource(Tex, Buf, bSRGB))
		{
			++Updated;
			if (bSavePackages)
			{
				IsrionCanvasHelpers::SavePackageToDisk(Tex->GetOutermost(), Tex);
			}
		}
	};
	CommitTex(CurrentSlot.BaseColorTex.Get(), BaseColorPixels, true);
	CommitTex(CurrentSlot.RMTex.Get(), RMPixels, false);
	CommitTex(CurrentSlot.NormalTex.Get(), NormalPixels, false);

	bHasUncommittedChanges = false;
	OutMessage = FString::Printf(TEXT("Сохранено текстур: %d (%dx%d)."), Updated, Width, Height);
	return Updated > 0;
}

void FIsrionTextureCanvas::BeginStroke()
{
	if (!HasTextureBuffers() || bStrokeActive)
	{
		return;
	}
	bStrokeActive = true;
	StrokeDirtyRect = FIntRect(0, 0, 0, 0);
	StrokePreBaseColor = BaseColorPixels;
	StrokePreRM = RMPixels;
	StrokePreNormal = NormalPixels;
}

void FIsrionTextureCanvas::EndStroke()
{
	if (!bStrokeActive)
	{
		return;
	}
	bStrokeActive = false;

	if (StrokeDirtyRect.Width() <= 0 || StrokeDirtyRect.Height() <= 0)
	{
		return;
	}

	const FIntRect Rect(
		FMath::Clamp(StrokeDirtyRect.Min.X, 0, Width - 1),
		FMath::Clamp(StrokeDirtyRect.Min.Y, 0, Height - 1),
		FMath::Clamp(StrokeDirtyRect.Max.X, 1, Width),
		FMath::Clamp(StrokeDirtyRect.Max.Y, 1, Height));

	FIsrionPaintUndoStep Step;
	Step.DirtyRect = Rect;
	const int32 RW = Rect.Width();
	const int32 RH = Rect.Height();

	auto CaptureChannel = [&](const TArray<FColor>& Pre, const TArray<FColor>& Post, TArray<FColor>& OutOld, TArray<FColor>& OutNew, bool& bOutChanged)
	{
		bOutChanged = false;
		if (Pre.Num() != Post.Num()) { return; }
		for (int32 Row = 0; Row < RH && !bOutChanged; ++Row)
		{
			const int32 RowStart = (Rect.Min.Y + Row) * Width + Rect.Min.X;
			if (FMemory::Memcmp(&Pre[RowStart], &Post[RowStart], RW * sizeof(FColor)) != 0)
			{
				bOutChanged = true;
			}
		}
		if (bOutChanged)
		{
			OutOld.SetNumUninitialized(RW * RH);
			OutNew.SetNumUninitialized(RW * RH);
			for (int32 Row = 0; Row < RH; ++Row)
			{
				const int32 SrcIdx = (Rect.Min.Y + Row) * Width + Rect.Min.X;
				FMemory::Memcpy(&OutOld[Row * RW], &Pre[SrcIdx], RW * sizeof(FColor));
				FMemory::Memcpy(&OutNew[Row * RW], &Post[SrcIdx], RW * sizeof(FColor));
			}
		}
	};

	CaptureChannel(StrokePreBaseColor, BaseColorPixels, Step.OldBaseColor, Step.NewBaseColor, Step.bHasBaseColor);
	CaptureChannel(StrokePreRM, RMPixels, Step.OldRM, Step.NewRM, Step.bHasRM);
	CaptureChannel(StrokePreNormal, NormalPixels, Step.OldNormal, Step.NewNormal, Step.bHasNormal);

	if (Step.bHasBaseColor || Step.bHasRM || Step.bHasNormal)
	{
		UndoStack.Add(MoveTemp(Step));
		if (UndoStack.Num() > MaxUndoSteps)
		{
			UndoStack.RemoveAt(0);
		}
		RedoStack.Reset();
		bHasUncommittedChanges = true;
		PushDirtyRectToGPU(Rect);
	}
}

bool FIsrionTextureCanvas::Undo()
{
	if (UndoStack.Num() == 0 || !HasTextureBuffers())
	{
		return false;
	}
	FIsrionPaintUndoStep Step = UndoStack.Pop();
	const FIntRect& Rect = Step.DirtyRect;
	const int32 RW = Rect.Width();
	const int32 RH = Rect.Height();

	auto ApplyPatch = [&](const TArray<FColor>& Patch, TArray<FColor>& Target)
	{
		for (int32 Row = 0; Row < RH; ++Row)
		{
			const int32 DstIdx = (Rect.Min.Y + Row) * Width + Rect.Min.X;
			FMemory::Memcpy(&Target[DstIdx], &Patch[Row * RW], RW * sizeof(FColor));
		}
	};
	if (Step.bHasBaseColor) { ApplyPatch(Step.OldBaseColor, BaseColorPixels); }
	if (Step.bHasRM)        { ApplyPatch(Step.OldRM,        RMPixels); }
	if (Step.bHasNormal)    { BindLiveNormalOnActiveMIDs(); ApplyPatch(Step.OldNormal, NormalPixels); }

	RedoStack.Add(MoveTemp(Step));
	bHasUncommittedChanges = true;
	PushDirtyRectToGPU(Rect);
	return true;
}

bool FIsrionTextureCanvas::Redo()
{
	if (RedoStack.Num() == 0 || !HasTextureBuffers())
	{
		return false;
	}
	FIsrionPaintUndoStep Step = RedoStack.Pop();
	const FIntRect& Rect = Step.DirtyRect;
	const int32 RW = Rect.Width();
	const int32 RH = Rect.Height();

	auto ApplyPatch = [&](const TArray<FColor>& Patch, TArray<FColor>& Target)
	{
		for (int32 Row = 0; Row < RH; ++Row)
		{
			const int32 DstIdx = (Rect.Min.Y + Row) * Width + Rect.Min.X;
			FMemory::Memcpy(&Target[DstIdx], &Patch[Row * RW], RW * sizeof(FColor));
		}
	};
	if (Step.bHasBaseColor) { ApplyPatch(Step.NewBaseColor, BaseColorPixels); }
	if (Step.bHasRM)        { ApplyPatch(Step.NewRM,        RMPixels); }
	if (Step.bHasNormal)    { BindLiveNormalOnActiveMIDs(); ApplyPatch(Step.NewNormal, NormalPixels); }

	UndoStack.Add(MoveTemp(Step));
	bHasUncommittedChanges = true;
	PushDirtyRectToGPU(Rect);
	return true;
}

// =================================================================================================
// FIsrionTextureCanvas - 3D Brush Rasterizer, Flood Fills & Sampling
// =================================================================================================

bool FIsrionTextureCanvas::SampleSurfaceAtHit(
	const FIsrionPaintMeshCache& MeshCache,
	const FVector2D& HitUV,
	FLinearColor& OutBaseColor,
	float& OutRoughness,
	float& OutMetallic,
	float& OutAO) const
{
	if (!HasTextureBuffers())
	{
		return false;
	}
	const float U = HitUV.X - FMath::FloorToFloat(static_cast<float>(HitUV.X));
	const float V = HitUV.Y - FMath::FloorToFloat(static_cast<float>(HitUV.Y));
	const int32 TX = FMath::Clamp(FMath::FloorToInt(U * Width), 0, Width - 1);
	const int32 TY = FMath::Clamp(FMath::FloorToInt(V * Height), 0, Height - 1);
	const int32 Idx = TY * Width + TX;

	OutBaseColor = FLinearColor(BaseColorPixels[Idx]);
	OutAO = RMPixels[Idx].R / 255.0f;
	OutRoughness = RMPixels[Idx].G / 255.0f;
	OutMetallic = RMPixels[Idx].B / 255.0f;
	return true;
}

bool FIsrionTextureCanvas::ApplyBrushStroke3D(
	const FIsrionPaintMeshCache& MeshCache,
	const FVector& HitPos,
	const FVector& HitNormal,
	const FVector& StrokeDelta3D,
	const FIsrionMeshPaintBrushSettings& Settings,
	bool bHasCloneSource,
	const FVector& CloneOffset3D,
	bool bEraseMask)
{
	if (!HasTextureBuffers())
	{
		return false;
	}

	const bool bAutoStroke = !bStrokeActive;
	if (bAutoStroke)
	{
		BeginStroke();
	}

	// Pre-sample heal ring average color if using HealInpaint
	FLinearColor HealRingColor = FLinearColor::Black;
	float HealRingRough = 0.5f;
	float HealRingMet = 0.0f;
	int32 HealCount = 0;

	const bool bMultiSharedSlots = SharedBaseColorSlots.Num() > 1;
	auto IsSlotEditable = [&](int32 TriSlotIdx) -> bool
	{
		return bMultiSharedSlots ? SharedBaseColorSlots.Contains(TriSlotIdx) : (TriSlotIdx == CurrentSlot.SlotIndex);
	};

	TArray<int32> CandTris;
	auto GatherAt = [&](const FVector& CenterPos, const FVector& CenterNorm) -> bool
	{
		MeshCache.GatherTrianglesInSphere(CenterPos, Settings.BrushRadiusCm, bMultiSharedSlots ? -1 : CurrentSlot.SlotIndex, CandTris);
		if (bMultiSharedSlots)
		{
			CandTris.RemoveAll([&](int32 TID) { return !IsSlotEditable(MeshCache.GetTriangles()[TID].MaterialIndex); });
		}
		if (CandTris.Num() == 0)
		{
			return false;
		}

		const float InnerFrac = 1.0f - FMath::Clamp(Settings.BrushFalloff, 0.0f, 0.99f);
		const FVector3f C3(CenterPos);
		const FVector3f N3(CenterNorm.GetSafeNormal());

		// Read-only reference buffers for HealInpaint / SmudgeBlur / CloneStamp (zero 64MB per-substep allocation!)
		const TArray<FColor>& ReadRefBC = (StrokePreBaseColor.Num() == BaseColorPixels.Num()) ? StrokePreBaseColor : BaseColorPixels;
		const TArray<FColor>& ReadRefNorm = (StrokePreNormal.Num() == NormalPixels.Num()) ? StrokePreNormal : NormalPixels;

		if (Settings.ActiveTool == EIsrionPaintTool::HealInpaint)
		{
			// Find the exact triangle under brush center to lock onto its UV island, surface plane & clean color
			int32 CenterIsland = -1;
			FColor CenterColSRGB(0, 0, 0, 255);
			bool bHasCenterCol = false;
			float BestCenterDistSq = FLT_MAX;
			for (int32 TID : CandTris)
			{
				const FIsrionPaintTri& Tri = MeshCache.GetTriangles()[TID];
				const FVector3f TC = (Tri.Pos[0] + Tri.Pos[1] + Tri.Pos[2]) / 3.0f;
				const float D2 = FVector3f::DistSquared(TC, C3);
				if (D2 < BestCenterDistSq)
				{
					BestCenterDistSq = D2;
					CenterIsland = Tri.UVIslandId;
					const FVector2f CUV = (Tri.UV[0] + Tri.UV[1] + Tri.UV[2]) / 3.0f;
					const int32 CTX = FMath::Clamp(FMath::FloorToInt((CUV.X - FMath::FloorToFloat(CUV.X)) * Width), 0, Width - 1);
					const int32 CTY = FMath::Clamp(FMath::FloorToInt((CUV.Y - FMath::FloorToFloat(CUV.Y)) * Height), 0, Height - 1);
					CenterColSRGB = ReadRefBC[CTY * Width + CTX];
					bHasCenterCol = true;
				}
			}
			const float CenterSR = CenterColSRGB.R / 255.0f;
			const float CenterSG = CenterColSRGB.G / 255.0f;
			const float CenterSB = CenterColSRGB.B / 255.0f;
			const float CenterLum = 0.2126f * CenterSR + 0.7152f * CenterSG + 0.0722f * CenterSB;
			const bool bCenterIsCleanNonBlack = bHasCenterCol && (CenterLum >= 0.10f);

			// Tight coplanar front-surface ring right outside brush perimeter (scales cleanly down to 0.01 cm micro-brushes)
			const float RingOuter = Settings.BrushRadiusCm + FMath::Clamp(Settings.BrushRadiusCm * 0.45f, 0.08f, 2.5f);
			const float RingInner = Settings.BrushRadiusCm * 0.85f;
			const float RingMinSq = FMath::Square(RingInner);
			const float RingMaxSq = FMath::Square(RingOuter);
			const float MaxPlaneOffset = FMath::Max(0.10f, Settings.BrushRadiusCm * 0.30f);

			TArray<int32> RingTris;
			MeshCache.GatherTrianglesInSphere(CenterPos, RingOuter * 1.05f, bMultiSharedSlots ? -1 : CurrentSlot.SlotIndex, RingTris);
			if (bMultiSharedSlots)
			{
				RingTris.RemoveAll([&](int32 TID) { return !IsSlotEditable(MeshCache.GetTriangles()[TID].MaterialIndex); });
			}

			struct FHealSample
			{
				float SR, SG, SB;
				FLinearColor Lin;
				float Rough;
				float Met;
				float Weight; // 3D triangle area * UV-island affinity (eliminates dense-belt triangle bias!)
			};
			TArray<FHealSample> Samples;
			Samples.Reserve(256);

			auto AddSampleFromUV = [&](const FVector2f& UV, float SampleWeight)
			{
				const int32 TX = FMath::Clamp(FMath::FloorToInt((UV.X - FMath::FloorToFloat(UV.X)) * Width), 0, Width - 1);
				const int32 TY = FMath::Clamp(FMath::FloorToInt((UV.Y - FMath::FloorToFloat(UV.Y)) * Height), 0, Height - 1);
				const FColor C = ReadRefBC[TY * Width + TX];
				const float SR = C.R / 255.0f;
				const float SG = C.G / 255.0f;
				const float SB = C.B / 255.0f;
				// Reject pitch-black Tripo stain pixels from the ring sample
				const float Lum = 0.2126f * SR + 0.7152f * SG + 0.0722f * SB;
				if (Lum < 0.06f) { return; }
				FHealSample S;
				S.SR = SR; S.SG = SG; S.SB = SB;
				S.Lin = FLinearColor(C);
				S.Rough = RMPixels[TY * Width + TX].G / 255.0f;
				S.Met = RMPixels[TY * Width + TX].B / 255.0f;
				S.Weight = FMath::Max(0.001f, SampleWeight);
				Samples.Add(S);
			};

			for (int32 TID : RingTris)
			{
				const FIsrionPaintTri& Tri = MeshCache.GetTriangles()[TID];
				if (!N3.IsNearlyZero())
				{
					// Reject raised/angled edges like belt bevels & collars (>~56 deg from surface normal)
					if (FVector3f::DotProduct(Tri.FaceNormal, N3) < 0.55f)
					{
						continue;
					}
					const FVector3f TriCenter = (Tri.Pos[0] + Tri.Pos[1] + Tri.Pos[2]) / 3.0f;
					// Reject out-of-plane raised geometry (e.g. leather belt protruding above blue dress!)
					if (FMath::Abs(FVector3f::DotProduct(TriCenter - C3, N3)) > MaxPlaneOffset)
					{
						continue;
					}
					const float DSq = FVector3f::DistSquared(TriCenter, C3);
					if (DSq >= RingMinSq && DSq <= RingMaxSq)
					{
						const float TriArea = 0.5f * FVector3f::CrossProduct(Tri.Pos[1] - Tri.Pos[0], Tri.Pos[2] - Tri.Pos[0]).Size();
						const float IslandBoost = (CenterIsland >= 0 && Tri.UVIslandId == CenterIsland) ? 4.0f : 1.0f;
						AddSampleFromUV((Tri.UV[0] + Tri.UV[1] + Tri.UV[2]) / 3.0f, TriArea * IslandBoost);
					}
				}
				else
				{
					const FVector3f TriCenter = (Tri.Pos[0] + Tri.Pos[1] + Tri.Pos[2]) / 3.0f;
					const float DSq = FVector3f::DistSquared(TriCenter, C3);
					if (DSq >= RingMinSq && DSq <= RingMaxSq)
					{
						const float TriArea = 0.5f * FVector3f::CrossProduct(Tri.Pos[1] - Tri.Pos[0], Tri.Pos[2] - Tri.Pos[0]).Size();
						const float IslandBoost = (CenterIsland >= 0 && Tri.UVIslandId == CenterIsland) ? 4.0f : 1.0f;
						AddSampleFromUV((Tri.UV[0] + Tri.UV[1] + Tri.UV[2]) / 3.0f, TriArea * IslandBoost);
					}
				}
			}

			// Fallback: sample clean perimeter vertices of CandTris (same plane & UV island preferred) if ring was sparse
			if (Samples.Num() == 0)
			{
				for (int32 TID : CandTris)
				{
					const FIsrionPaintTri& Tri = MeshCache.GetTriangles()[TID];
					if (Settings.bSurfaceNormalCheck && !N3.IsNearlyZero() && FVector3f::DotProduct(Tri.FaceNormal, N3) < 0.25f)
					{
						continue;
					}
					const float TriArea = 0.5f * FVector3f::CrossProduct(Tri.Pos[1] - Tri.Pos[0], Tri.Pos[2] - Tri.Pos[0]).Size();
					const float IslandBoost = (CenterIsland >= 0 && Tri.UVIslandId == CenterIsland) ? 4.0f : 1.0f;
					for (int32 k = 0; k < 3; ++k)
					{
						if (FVector3f::DistSquared(Tri.Pos[k], C3) >= RingMinSq * 0.45f)
						{
							AddSampleFromUV(Tri.UV[k], TriArea * IslandBoost);
						}
					}
				}
			}

			// Area-weighted dominant-cluster selection (with affinity to non-black center color so blue dress never pulls brown belt!)
			HealCount = 0;
			if (Samples.Num() > 0)
			{
				const int32 Step = FMath::Max(1, Samples.Num() / 96);
				const float ClusterTolSq = 0.14f * 0.14f * 3.0f;
				const float CenterAffinityTolSq = 0.28f * 0.28f * 3.0f;
				int32 BestCenterIdx = 0;
				float BestSupport = -1.0f;
				for (int32 i = 0; i < Samples.Num(); i += Step)
				{
					float Support = 0.0f;
					const FHealSample& A = Samples[i];
					for (int32 j = 0; j < Samples.Num(); j += Step)
					{
						const FHealSample& B = Samples[j];
						const float D2 = FMath::Square(A.SR - B.SR) + FMath::Square(A.SG - B.SG) + FMath::Square(A.SB - B.SB);
						if (D2 <= ClusterTolSq) { Support += B.Weight; }
					}
					if (bCenterIsCleanNonBlack)
					{
						const float DistToCenter = FMath::Square(A.SR - CenterSR) + FMath::Square(A.SG - CenterSG) + FMath::Square(A.SB - CenterSB);
						if (DistToCenter <= CenterAffinityTolSq)
						{
							Support *= 2.8f;
						}
					}
					if (Support > BestSupport)
					{
						BestSupport = Support;
						BestCenterIdx = i;
					}
				}

				const FHealSample& ModeCol = Samples[BestCenterIdx];
				FVector4f SumBC(0, 0, 0, 0);
				float SumR = 0.0f, SumM = 0.0f, SumW = 0.0f;
				for (const FHealSample& S : Samples)
				{
					const float D2 = FMath::Square(S.SR - ModeCol.SR) + FMath::Square(S.SG - ModeCol.SG) + FMath::Square(S.SB - ModeCol.SB);
					if (D2 <= ClusterTolSq)
					{
						SumBC += FVector4f(S.Lin.R * S.Weight, S.Lin.G * S.Weight, S.Lin.B * S.Weight, S.Weight);
						SumR += S.Rough * S.Weight;
						SumM += S.Met * S.Weight;
						SumW += S.Weight;
						++HealCount;
					}
				}
				if (HealCount > 0 && SumW > 1e-6f)
				{
					HealRingColor = FLinearColor(SumBC.X / SumW, SumBC.Y / SumW, SumBC.Z / SumW, 1.0f);
					HealRingRough = SumR / SumW;
					HealRingMet = SumM / SumW;
				}
			}
		}

		// Clone Stamp UV lookup helper via mesh closest triangle
		TArray<int32> CloneTris;
		if (Settings.ActiveTool == EIsrionPaintTool::CloneStamp && bHasCloneSource)
		{
			MeshCache.GatherTrianglesInSphere(CenterPos + CloneOffset3D, Settings.BrushRadiusCm * 1.35f, bMultiSharedSlots ? -1 : CurrentSlot.SlotIndex, CloneTris);
			if (bMultiSharedSlots)
			{
				CloneTris.RemoveAll([&](int32 TID) { return !IsSlotEditable(MeshCache.GetTriangles()[TID].MaterialIndex); });
			}
		}

		struct FFreckleSpot
		{
			FVector3f Pos;
			FVector3f AxisA;
			FVector3f AxisB;
			float RadiusA;
			float RadiusB;
			float Weight;
			float WarmMul;
		};
		TArray<FFreckleSpot> FreckleSpots;
		if (Settings.ActiveTool == EIsrionPaintTool::Freckles)
		{
			static uint32 FreckleDabCounter = 1u;
			const uint32 PosHash = HashCombine(
				HashCombine(GetTypeHash(FMath::RoundToInt(C3.X * 100.0f)), GetTypeHash(FMath::RoundToInt(C3.Y * 100.0f))),
				GetTypeHash(FMath::RoundToInt(C3.Z * 100.0f)));
			FRandomStream Rng(static_cast<int32>(PosHash ^ (FreckleDabCounter++ * 2654435761u)));

			FVector3f T1, T2;
			const FVector3f RefN = N3.IsNearlyZero() ? FVector3f(0.0f, 1.0f, 0.0f) : N3;
			RefN.FindBestAxisVectors(T1, T2);

			const float BrushR = FMath::Max(0.10f, Settings.BrushRadiusCm);
			const float Density = FMath::Clamp(Settings.FreckleDensity, 0.10f, 1.0f);
			const float BaseSize = FMath::Clamp(Settings.FreckleSizeCm, 0.02f, 0.35f);
			const float AreaCm2 = PI * BrushR * BrushR;
			const int32 TargetSpots = FMath::Clamp(FMath::RoundToInt(AreaCm2 * FMath::Lerp(1.2f, 5.2f, Density)), 3, 64);
			FreckleSpots.Reserve(TargetSpots);

			for (int32 s = 0; s < TargetSpots; ++s)
			{
				FVector3f SpotPos = C3;
				float NormR = 0.0f;
				bool bAccepted = false;
				for (int32 Attempt = 0; Attempt < 3; ++Attempt)
				{
					const float Ang = Rng.FRandRange(0.0f, 2.0f * PI);
					NormR = FMath::Pow(Rng.FRand(), 0.72f);
					const float DistR = BrushR * NormR * 0.92f;
					SpotPos = C3 + T1 * (DistR * FMath::Cos(Ang)) + T2 * (DistR * FMath::Sin(Ang));

					// Keep freckles organically spaced instead of clumping on top of each other
					const float MinSepSq = FMath::Square(BaseSize * 1.45f);
					bool bTooClose = false;
					for (const FFreckleSpot& Existing : FreckleSpots)
					{
						if (FVector3f::DistSquared(Existing.Pos, SpotPos) < MinSepSq)
						{
							bTooClose = true;
							break;
						}
					}
					if (!bTooClose || Attempt == 2)
					{
						bAccepted = true;
						break;
					}
				}
				if (!bAccepted)
				{
					continue;
				}

				const float EdgeFade = (NormR <= InnerFrac)
					? 1.0f
					: (1.0f - FMath::SmoothStep(InnerFrac, 1.0f, NormR));
				const float SpotRad = BaseSize * Rng.FRandRange(0.50f, 1.50f);
				const float Aspect = Rng.FRandRange(0.76f, 1.32f);
				const float Rot = Rng.FRandRange(0.0f, PI);
				const float C = FMath::Cos(Rot);
				const float S = FMath::Sin(Rot);

				FFreckleSpot Spot;
				Spot.Pos = SpotPos;
				Spot.AxisA = T1 * C + T2 * S;
				Spot.AxisB = -T1 * S + T2 * C;
				Spot.RadiusA = SpotRad * Aspect;
				Spot.RadiusB = SpotRad / Aspect;
				Spot.Weight = Rng.FRandRange(0.38f, 1.0f) * FMath::Max(0.18f, EdgeFade);
				Spot.WarmMul = Rng.FRandRange(0.82f, 1.18f);
				FreckleSpots.Add(Spot);
			}
		}

		FIntRect LocalDirty(0, 0, 0, 0);
		TSet<int32> VisitedTexels;
		VisitedTexels.Reserve(2048);

		for (int32 TID : CandTris)
		{
			const FIsrionPaintTri& Tri = MeshCache.GetTriangles()[TID];
			if (Settings.bSurfaceNormalCheck && !N3.IsNearlyZero())
			{
				if (FVector3f::DotProduct(Tri.FaceNormal, N3) < -0.25f)
				{
					continue;
				}
			}

			// Compute UV bounding box in texels (with 1-px seam margin)
			float MinU = FMath::Min3(Tri.UV[0].X, Tri.UV[1].X, Tri.UV[2].X);
			float MaxU = FMath::Max3(Tri.UV[0].X, Tri.UV[1].X, Tri.UV[2].X);
			float MinV = FMath::Min3(Tri.UV[0].Y, Tri.UV[1].Y, Tri.UV[2].Y);
			float MaxV = FMath::Max3(Tri.UV[0].Y, Tri.UV[1].Y, Tri.UV[2].Y);

			const int32 X0 = FMath::FloorToInt(MinU * Width) - 1;
			const int32 X1 = FMath::CeilToInt(MaxU * Width) + 1;
			const int32 Y0 = FMath::FloorToInt(MinV * Height) - 1;
			const int32 Y1 = FMath::CeilToInt(MaxV * Height) + 1;

			// Guard against degenerate giant UVs
			if ((X1 - X0) > Width / 2 || (Y1 - Y0) > Height / 2)
			{
				continue;
			}

			const FVector2f A = Tri.UV[0];
			const FVector2f B = Tri.UV[1];
			const FVector2f C = Tri.UV[2];
			const FVector2f V0 = B - A;
			const FVector2f V1 = C - A;
			const float Denom = V0.X * V1.Y - V1.X * V0.Y;
			if (FMath::Abs(Denom) < 1e-8f)
			{
				continue;
			}
			const float InvDenom = 1.0f / Denom;

			// Guarantee sub-texel micro-brushes (0.01..0.10 cm) never skip pixels on 1K/2K/4K textures
			const float TriArea3D = 0.5f * FVector3f::CrossProduct(Tri.Pos[1] - Tri.Pos[0], Tri.Pos[2] - Tri.Pos[0]).Size();
			const float TriAreaTexels = 0.5f * FMath::Abs(Denom) * static_cast<float>(Width) * static_cast<float>(Height);
			const float TexelWorldSize = (TriAreaTexels > 1e-4f) ? FMath::Sqrt(TriArea3D / TriAreaTexels) : 0.0f;
			const float EffRadius = FMath::Max(Settings.BrushRadiusCm, TexelWorldSize * 0.75f);
			const float EffRadiusSq = FMath::Square(EffRadius);

			for (int32 RawY = Y0; RawY <= Y1; ++RawY)
			{
				const int32 TY = ((RawY % Height) + Height) % Height;
				const float VCoord = (RawY + 0.5f) / static_cast<float>(Height);
				for (int32 RawX = X0; RawX <= X1; ++RawX)
				{
					const int32 TX = ((RawX % Width) + Width) % Width;
					const float UCoord = (RawX + 0.5f) / static_cast<float>(Width);

					const FVector2f P(UCoord, VCoord);
					const FVector2f V2 = P - A;
					const float BaryU = (V2.X * V1.Y - V1.X * V2.Y) * InvDenom;
					const float BaryV = (V0.X * V2.Y - V2.X * V0.Y) * InvDenom;
					const float BaryW = 1.0f - BaryU - BaryV;

					// Allow small barycentric margin across UV seams so tiny Tripo triangles never drop out
					const float TexelEps = FMath::Max(0.015f, 1.5f / static_cast<float>(FMath::Min(Width, Height)));
					if (BaryU < -TexelEps || BaryV < -TexelEps || BaryW < -TexelEps)
					{
						continue;
					}

					const float ClampedU = FMath::Clamp(BaryU, 0.0f, 1.0f);
					const float ClampedV = FMath::Clamp(BaryV, 0.0f, 1.0f - ClampedU);
					const float ClampedW = 1.0f - ClampedU - ClampedV;
					const FVector3f P3D = Tri.Pos[0] * ClampedW + Tri.Pos[1] * ClampedU + Tri.Pos[2] * ClampedV;
					const float DistSq = FVector3f::DistSquared(P3D, C3);
					if (DistSq > EffRadiusSq)
					{
						continue;
					}

					const int32 PixelIdx = TY * Width + TX;
					if (VisitedTexels.Contains(PixelIdx))
					{
						continue;
					}
					VisitedTexels.Add(PixelIdx);

					const float DistNorm = FMath::Sqrt(DistSq) / FMath::Max(0.005f, EffRadius);
					const float FalloffAlpha = (DistNorm <= InnerFrac)
						? 1.0f
						: (1.0f - FMath::SmoothStep(InnerFrac, 1.0f, DistNorm));
					const float Alpha = FMath::Clamp(Settings.BrushStrength * FalloffAlpha, 0.0f, 1.0f);
					if (Alpha <= 0.001f)
					{
						continue;
					}

					if (Settings.ActiveTool == EIsrionPaintTool::HairMaskBrush)
					{
						HairMask[PixelIdx] = bEraseMask ? 0 : 255;
						bShowHairMaskOverlay = true;
						ExpandDirtyRect(LocalDirty, TX, TY);
						continue;
					}

					if (Settings.ActiveTool == EIsrionPaintTool::Brush)
					{
						if (Settings.bPaintBaseColor)
						{
							const FLinearColor Cur(BaseColorPixels[PixelIdx]);
							const FLinearColor Out = FMath::Lerp(Cur, Settings.PaintColor, Alpha);
							BaseColorPixels[PixelIdx] = Out.ToFColor(true);
						}
						if (Settings.bPaintRoughness)
						{
							const float CurR = RMPixels[PixelIdx].G / 255.0f;
							RMPixels[PixelIdx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(CurR, Settings.TargetRoughness, Alpha) * 255.0f), 0, 255));
						}
						if (Settings.bPaintMetallic)
						{
							const float CurM = RMPixels[PixelIdx].B / 255.0f;
							RMPixels[PixelIdx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(CurM, Settings.TargetMetallic, Alpha) * 255.0f), 0, 255));
						}
						if (Settings.bPaintAO)
						{
							const float CurA = RMPixels[PixelIdx].R / 255.0f;
							RMPixels[PixelIdx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(CurA, Settings.TargetAO, Alpha) * 255.0f), 0, 255));
						}
						if (Settings.bFlattenNormals)
						{
							BindLiveNormalOnActiveMIDs();
							NormalPixels[PixelIdx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].R, 128.0f, Alpha)), 0, 255));
							NormalPixels[PixelIdx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].G, 128.0f, Alpha)), 0, 255));
							NormalPixels[PixelIdx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].B, 255.0f, Alpha)), 0, 255));
						}
					}
					else if (Settings.ActiveTool == EIsrionPaintTool::EraseToBackup)
					{
						const FLinearColor Cur(BaseColorPixels[PixelIdx]);
						const FLinearColor Bak(BackupBaseColor[PixelIdx]);
						BaseColorPixels[PixelIdx] = FMath::Lerp(Cur, Bak, Alpha).ToFColor(true);
						RMPixels[PixelIdx].R = static_cast<uint8>(FMath::RoundToInt(FMath::Lerp<float>(RMPixels[PixelIdx].R, BackupRM[PixelIdx].R, Alpha)));
						RMPixels[PixelIdx].G = static_cast<uint8>(FMath::RoundToInt(FMath::Lerp<float>(RMPixels[PixelIdx].G, BackupRM[PixelIdx].G, Alpha)));
						RMPixels[PixelIdx].B = static_cast<uint8>(FMath::RoundToInt(FMath::Lerp<float>(RMPixels[PixelIdx].B, BackupRM[PixelIdx].B, Alpha)));
						if (bLiveNormalBound)
						{
							NormalPixels[PixelIdx].R = static_cast<uint8>(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].R, BackupNormal[PixelIdx].R, Alpha)));
							NormalPixels[PixelIdx].G = static_cast<uint8>(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].G, BackupNormal[PixelIdx].G, Alpha)));
							NormalPixels[PixelIdx].B = static_cast<uint8>(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].B, BackupNormal[PixelIdx].B, Alpha)));
						}
					}
					else if (Settings.ActiveTool == EIsrionPaintTool::HealInpaint)
					{
						if (HealCount > 0)
						{
							const FLinearColor Cur(BaseColorPixels[PixelIdx]);
							BaseColorPixels[PixelIdx] = FMath::Lerp(Cur, HealRingColor, Alpha).ToFColor(true);
							const float CurR = RMPixels[PixelIdx].G / 255.0f;
							const float CurM = RMPixels[PixelIdx].B / 255.0f;
							RMPixels[PixelIdx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(CurR, HealRingRough, Alpha) * 255.0f), 0, 255));
							RMPixels[PixelIdx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(CurM, HealRingMet, Alpha) * 255.0f), 0, 255));
						}
						// Automatically flatten baked Tripo hair-seam ridges in Normal Map!
						BindLiveNormalOnActiveMIDs();
						NormalPixels[PixelIdx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].R, 128.0f, Alpha)), 0, 255));
						NormalPixels[PixelIdx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].G, 128.0f, Alpha)), 0, 255));
						NormalPixels[PixelIdx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].B, 255.0f, Alpha)), 0, 255));
					}
					else if (Settings.ActiveTool == EIsrionPaintTool::SmudgeBlur)
					{
						FLinearColor Avg(0, 0, 0, 0);
						float AvgNR = 0.0f, AvgNG = 0.0f, AvgNB = 0.0f;
						int32 Cnt = 0;
						for (int32 DY = -2; DY <= 2; ++DY)
						{
							for (int32 DX = -2; DX <= 2; ++DX)
							{
								const int32 SX = FMath::Clamp(TX + DX, 0, Width - 1);
								const int32 SY = FMath::Clamp(TY + DY, 0, Height - 1);
								const int32 SIdx = SY * Width + SX;
								Avg += FLinearColor(ReadRefBC[SIdx]);
								AvgNR += ReadRefNorm[SIdx].R;
								AvgNG += ReadRefNorm[SIdx].G;
								AvgNB += ReadRefNorm[SIdx].B;
								++Cnt;
							}
						}
						const float InvCnt = 1.0f / static_cast<float>(FMath::Max(1, Cnt));
						Avg *= InvCnt;
						const FLinearColor Cur(BaseColorPixels[PixelIdx]);
						BaseColorPixels[PixelIdx] = FMath::Lerp(Cur, Avg, Alpha * 0.65f).ToFColor(true);

						// Also gently smooth/soften Normal Map ridges under SmudgeBlur
						BindLiveNormalOnActiveMIDs();
						const float NAlpha = Alpha * 0.55f;
						const float TargetNR = FMath::Lerp(AvgNR * InvCnt, 128.0f, 0.35f);
						const float TargetNG = FMath::Lerp(AvgNG * InvCnt, 128.0f, 0.35f);
						const float TargetNB = FMath::Lerp(AvgNB * InvCnt, 255.0f, 0.35f);
						NormalPixels[PixelIdx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].R, TargetNR, NAlpha)), 0, 255));
						NormalPixels[PixelIdx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].G, TargetNG, NAlpha)), 0, 255));
						NormalPixels[PixelIdx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].B, TargetNB, NAlpha)), 0, 255));
					}
					else if (Settings.ActiveTool == EIsrionPaintTool::CloneStamp && bHasCloneSource && CloneTris.Num() > 0)
					{
						const FVector3f TargetSample3D = P3D + FVector3f(CloneOffset3D);
						float BestDistSq = FLT_MAX;
						FVector2f BestCloneUV(0, 0);
						for (int32 CTID : CloneTris)
						{
							const FIsrionPaintTri& CT = MeshCache.GetTriangles()[CTID];
							const FVector3f CC = (CT.Pos[0] + CT.Pos[1] + CT.Pos[2]) / 3.0f;
							const float D2 = FVector3f::DistSquared(CC, TargetSample3D);
							if (D2 < BestDistSq)
							{
								BestDistSq = D2;
								const FVector3f E0 = CT.Pos[1] - CT.Pos[0];
								const FVector3f E1 = CT.Pos[2] - CT.Pos[0];
								const FVector3f Rel = TargetSample3D - CT.Pos[0];
								const float D00 = FVector3f::DotProduct(E0, E0);
								const float D01 = FVector3f::DotProduct(E0, E1);
								const float D11 = FVector3f::DotProduct(E1, E1);
								const float D20 = FVector3f::DotProduct(Rel, E0);
								const float D21 = FVector3f::DotProduct(Rel, E1);
								const float Det = D00 * D11 - D01 * D01;
								if (FMath::Abs(Det) > 1e-6f)
								{
									const float BU = FMath::Clamp((D11 * D20 - D01 * D21) / Det, 0.0f, 1.0f);
									const float BV = FMath::Clamp((D00 * D21 - D01 * D20) / Det, 0.0f, 1.0f - BU);
									const float BW = 1.0f - BU - BV;
									BestCloneUV = CT.UV[0] * BW + CT.UV[1] * BU + CT.UV[2] * BV;
								}
								else
								{
									BestCloneUV = (CT.UV[0] + CT.UV[1] + CT.UV[2]) / 3.0f;
								}
							}
						}
						const int32 CX = FMath::Clamp(FMath::FloorToInt((BestCloneUV.X - FMath::FloorToFloat(BestCloneUV.X)) * Width), 0, Width - 1);
						const int32 CY = FMath::Clamp(FMath::FloorToInt((BestCloneUV.Y - FMath::FloorToFloat(BestCloneUV.Y)) * Height), 0, Height - 1);
						const FLinearColor SrcCol(ReadRefBC[CY * Width + CX]);
						const FLinearColor CurCol(BaseColorPixels[PixelIdx]);
						BaseColorPixels[PixelIdx] = FMath::Lerp(CurCol, SrcCol, Alpha).ToFColor(true);
					}
					else if (Settings.ActiveTool == EIsrionPaintTool::Freckles)
					{
						float BestSpotAlpha = 0.0f;
						float BestWarm = 1.0f;
						const float MinSpotR = FMath::Max(0.01f, TexelWorldSize * 0.85f);
						for (const FFreckleSpot& Spot : FreckleSpots)
						{
							const FVector3f Rel = P3D - Spot.Pos;
							const float RA = FMath::Max(Spot.RadiusA, MinSpotR);
							const float RB = FMath::Max(Spot.RadiusB, MinSpotR);
							const float DA = FVector3f::DotProduct(Rel, Spot.AxisA) / RA;
							const float DB = FVector3f::DotProduct(Rel, Spot.AxisB) / RB;
							const float EllSq = DA * DA + DB * DB;
							if (EllSq >= 1.0f)
							{
								continue;
							}
							const float EllDist = FMath::Sqrt(EllSq);
							const float SoftMask = (1.0f - FMath::SmoothStep(0.18f, 1.0f, EllDist)) * Spot.Weight;
							if (SoftMask > BestSpotAlpha)
							{
								BestSpotAlpha = SoftMask;
								BestWarm = Spot.WarmMul;
							}
						}
						if (BestSpotAlpha <= 0.005f)
						{
							continue;
						}
						const FLinearColor Cur(BaseColorPixels[PixelIdx]);
						const FLinearColor FC(
							FMath::Clamp(Settings.FreckleColor.R * BestWarm, 0.0f, 1.0f),
							FMath::Clamp(Settings.FreckleColor.G * BestWarm, 0.0f, 1.0f),
							FMath::Clamp(Settings.FreckleColor.B * BestWarm, 0.0f, 1.0f),
							1.0f);
						// Natural multiply-tinted skin blend preserves nose/cheek highlights & shadows
						const FLinearColor MulSkin(
							Cur.R * FMath::Lerp(0.35f, 0.92f, FC.R),
							Cur.G * FMath::Lerp(0.28f, 0.86f, FC.G),
							Cur.B * FMath::Lerp(0.22f, 0.80f, FC.B),
							1.0f);
						const FLinearColor TargetCol = FMath::Lerp(MulSkin, FC, 0.35f);
						const float FinalAlpha = FMath::Clamp(BestSpotAlpha * Settings.BrushStrength * 0.85f, 0.0f, 0.92f);
						BaseColorPixels[PixelIdx] = FMath::Lerp(Cur, TargetCol, FinalAlpha).ToFColor(true);
					}
					else if (Settings.ActiveTool == EIsrionPaintTool::Blush)
					{
						// Ultra-soft cosmetic airbrush bloom: gently warms & rosies cheeks/nose while preserving skin shading & freckles
						const float SoftExp = FMath::Lerp(1.25f, 2.85f, FMath::Clamp(Settings.BlushSoftness, 0.20f, 1.0f));
						const float AirbrushMask = FMath::Pow(FMath::Clamp(1.0f - DistNorm, 0.0f, 1.0f), SoftExp);
						const float BlushAlpha = FMath::Clamp(AirbrushMask * Settings.BrushStrength * 0.16f, 0.0f, 0.32f);
						if (BlushAlpha <= 0.001f)
						{
							continue;
						}
						const FLinearColor Cur(BaseColorPixels[PixelIdx]);
						const FLinearColor BC = Settings.BlushColor;
						// Soft skin-preserving rosy multiply/overlay tint (keeps dark freckles & highlights intact)
						const FLinearColor RosyMul(
							FMath::Clamp(Cur.R * FMath::Lerp(0.88f, 1.06f, BC.R) + BC.R * 0.06f, 0.0f, 1.0f),
							FMath::Clamp(Cur.G * FMath::Lerp(0.55f, 0.92f, BC.G), 0.0f, 1.0f),
							FMath::Clamp(Cur.B * FMath::Lerp(0.52f, 0.90f, BC.B), 0.0f, 1.0f),
							1.0f);
						const FLinearColor TargetCol = FMath::Lerp(RosyMul, BC, 0.18f);
						FColor OutC = FMath::Lerp(Cur, TargetCol, BlushAlpha).ToFColor(true);
						OutC.A = BaseColorPixels[PixelIdx].A;
						BaseColorPixels[PixelIdx] = OutC;
					}
					else if (Settings.ActiveTool == EIsrionPaintTool::HairStrandBrush)
					{
						BindLiveNormalOnActiveMIDs();
						// Paint crisp multi-bristle hair strand noise along flow direction
						const float Phase = TX * Tri.FlowDirUV.Y - TY * Tri.FlowDirUV.X;
						const float Bristle = IsrionCanvasHelpers::ValueNoise1D(Phase * 0.85f);
						const FLinearColor Cur(BaseColorPixels[PixelIdx]);
						const FLinearColor ModPaint = Settings.PaintColor * FMath::Lerp(0.62f, 1.35f, Bristle);
						BaseColorPixels[PixelIdx] = FMath::Lerp(Cur, ModPaint, Alpha).ToFColor(true);
						// Slightly glossy hair roughness + subtle normal ridge
						RMPixels[PixelIdx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(RMPixels[PixelIdx].G / 255.0f, 0.32f, Alpha) * 255.0f), 0, 255));
						const float Slope = (IsrionCanvasHelpers::ValueNoise1D((Phase + 0.5f) * 0.85f) - Bristle) * 1.8f;
						const FVector3f Nrm(
							FMath::Clamp(-Tri.FlowDirUV.Y * Slope * Alpha, -0.7f, 0.7f),
							FMath::Clamp(Tri.FlowDirUV.X * Slope * Alpha, -0.7f, 0.7f),
							1.0f);
						const FVector3f NN = Nrm.GetSafeNormal();
						NormalPixels[PixelIdx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt((NN.X * 0.5f + 0.5f) * 255.0f), 0, 255));
						NormalPixels[PixelIdx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt((NN.Y * 0.5f + 0.5f) * 255.0f), 0, 255));
						NormalPixels[PixelIdx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt((NN.Z * 0.5f + 0.5f) * 255.0f), 0, 255));
					}

					ExpandDirtyRect(LocalDirty, TX, TY);
					ExpandDirtyRect(StrokeDirtyRect, TX, TY);
				}
			}
		}

		if (LocalDirty.Width() > 0 && LocalDirty.Height() > 0)
		{
			PushDirtyRectToGPU(LocalDirty);
			return true;
		}
		return (Settings.ActiveTool == EIsrionPaintTool::HairMaskBrush);
	};

	bool bModified = GatherAt(HitPos, HitNormal);
	if (Settings.bMirrorSymmetryX)
	{
		const FVector MirrorPos(-HitPos.X, HitPos.Y, HitPos.Z);
		const FVector MirrorNorm(-HitNormal.X, HitNormal.Y, HitNormal.Z);
		bModified |= GatherAt(MirrorPos, MirrorNorm);
	}

	if (bAutoStroke)
	{
		EndStroke();
	}
	return bModified;
}

static void RasterizeTriangleFlatFill(
	const FIsrionPaintTri& Tri,
	int32 Width,
	int32 Height,
	const FIsrionMeshPaintBrushSettings& Settings,
	TArray<FColor>& BaseColorPixels,
	TArray<FColor>& RMPixels,
	TArray<FColor>& NormalPixels,
	TSet<int32>& VisitedTexels,
	FIntRect& DirtyRect)
{
	const float MinU = FMath::Min3(Tri.UV[0].X, Tri.UV[1].X, Tri.UV[2].X);
	const float MaxU = FMath::Max3(Tri.UV[0].X, Tri.UV[1].X, Tri.UV[2].X);
	const float MinV = FMath::Min3(Tri.UV[0].Y, Tri.UV[1].Y, Tri.UV[2].Y);
	const float MaxV = FMath::Max3(Tri.UV[0].Y, Tri.UV[1].Y, Tri.UV[2].Y);

	const int32 X0 = FMath::FloorToInt(MinU * Width) - 1;
	const int32 X1 = FMath::CeilToInt(MaxU * Width) + 1;
	const int32 Y0 = FMath::FloorToInt(MinV * Height) - 1;
	const int32 Y1 = FMath::CeilToInt(MaxV * Height) + 1;
	if ((X1 - X0) > Width / 2 || (Y1 - Y0) > Height / 2)
	{
		return;
	}

	const FVector2f A = Tri.UV[0];
	const FVector2f B = Tri.UV[1];
	const FVector2f C = Tri.UV[2];
	const FVector2f V0 = B - A;
	const FVector2f V1 = C - A;
	const float Denom = V0.X * V1.Y - V1.X * V0.Y;
	if (FMath::Abs(Denom) < 1e-8f) { return; }
	const float InvDenom = 1.0f / Denom;
	const float TexelEps = 1.5f / static_cast<float>(FMath::Min(Width, Height));
	const float Alpha = FMath::Clamp(Settings.BrushStrength, 0.05f, 1.0f);

	for (int32 RawY = Y0; RawY <= Y1; ++RawY)
	{
		const int32 TY = ((RawY % Height) + Height) % Height;
		const float VCoord = (RawY + 0.5f) / static_cast<float>(Height);
		for (int32 RawX = X0; RawX <= X1; ++RawX)
		{
			const int32 TX = ((RawX % Width) + Width) % Width;
			const float UCoord = (RawX + 0.5f) / static_cast<float>(Width);
			const FVector2f V2(UCoord - A.X, VCoord - A.Y);
			const float BU = (V2.X * V1.Y - V1.X * V2.Y) * InvDenom;
			const float BV = (V0.X * V2.Y - V2.X * V0.Y) * InvDenom;
			const float BW = 1.0f - BU - BV;
			if (BU < -TexelEps || BV < -TexelEps || BW < -TexelEps) { continue; }

			const int32 PixelIdx = TY * Width + TX;
			if (VisitedTexels.Contains(PixelIdx)) { continue; }
			VisitedTexels.Add(PixelIdx);

			if (Settings.bPaintBaseColor)
			{
				const FLinearColor Cur(BaseColorPixels[PixelIdx]);
				BaseColorPixels[PixelIdx] = FMath::Lerp(Cur, Settings.PaintColor, Alpha).ToFColor(true);
			}
			if (Settings.bPaintRoughness)
			{
				const float CurR = RMPixels[PixelIdx].G / 255.0f;
				RMPixels[PixelIdx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(CurR, Settings.TargetRoughness, Alpha) * 255.0f), 0, 255));
			}
			if (Settings.bPaintMetallic)
			{
				const float CurM = RMPixels[PixelIdx].B / 255.0f;
				RMPixels[PixelIdx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(CurM, Settings.TargetMetallic, Alpha) * 255.0f), 0, 255));
			}
			if (Settings.bPaintAO)
			{
				const float CurA = RMPixels[PixelIdx].R / 255.0f;
				RMPixels[PixelIdx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(CurA, Settings.TargetAO, Alpha) * 255.0f), 0, 255));
			}
			if (Settings.bFlattenNormals && NormalPixels.IsValidIndex(PixelIdx))
			{
				NormalPixels[PixelIdx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].R, 128.0f, Alpha)), 0, 255));
				NormalPixels[PixelIdx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].G, 128.0f, Alpha)), 0, 255));
				NormalPixels[PixelIdx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[PixelIdx].B, 255.0f, Alpha)), 0, 255));
			}

			if (DirtyRect.Width() <= 0 || DirtyRect.Height() <= 0)
			{
				DirtyRect = FIntRect(TX, TY, TX + 1, TY + 1);
			}
			else
			{
				DirtyRect.Min.X = FMath::Min(DirtyRect.Min.X, TX);
				DirtyRect.Min.Y = FMath::Min(DirtyRect.Min.Y, TY);
				DirtyRect.Max.X = FMath::Max(DirtyRect.Max.X, TX + 1);
				DirtyRect.Max.Y = FMath::Max(DirtyRect.Max.Y, TY + 1);
			}
		}
	}
}

bool FIsrionTextureCanvas::FillUVIsland(const FIsrionPaintMeshCache& MeshCache, int32 HitTriIndex, const FIsrionMeshPaintBrushSettings& Settings)
{
	if (!HasTextureBuffers() || !MeshCache.GetTriangles().IsValidIndex(HitTriIndex))
	{
		return false;
	}
	const int32 TargetIsland = MeshCache.GetTriangles()[HitTriIndex].UVIslandId;
	const bool bMultiShared = SharedBaseColorSlots.Num() > 1;
	BeginStroke();
	TSet<int32> Visited;
	if (Settings.bFlattenNormals)
	{
		BindLiveNormalOnActiveMIDs();
	}
	for (const FIsrionPaintTri& Tri : MeshCache.GetTriangles())
	{
		const bool bSlotOk = bMultiShared ? SharedBaseColorSlots.Contains(Tri.MaterialIndex) : (Tri.MaterialIndex == CurrentSlot.SlotIndex);
		if (bSlotOk && Tri.UVIslandId == TargetIsland)
		{
			RasterizeTriangleFlatFill(Tri, Width, Height, Settings, BaseColorPixels, RMPixels, NormalPixels, Visited, StrokeDirtyRect);
		}
	}
	EndStroke();
	return Visited.Num() > 0;
}

bool FIsrionTextureCanvas::FillColorWand(const FIsrionPaintMeshCache& MeshCache, const FVector2D& HitUV, int32 HitTriIndex, const FIsrionMeshPaintBrushSettings& Settings)
{
	if (!HasTextureBuffers())
	{
		return false;
	}
	const float U = HitUV.X - FMath::FloorToFloat(static_cast<float>(HitUV.X));
	const float V = HitUV.Y - FMath::FloorToFloat(static_cast<float>(HitUV.Y));
	const int32 SeedX = FMath::Clamp(FMath::FloorToInt(U * Width), 0, Width - 1);
	const int32 SeedY = FMath::Clamp(FMath::FloorToInt(V * Height), 0, Height - 1);

	// Compare in perceptual sRGB [0..1] so ColorWandTolerance behaves uniformly on dark cloth/hair AND light skin!
	const FColor SeedSRGB = BaseColorPixels[SeedY * Width + SeedX];
	const float SeedR = SeedSRGB.R / 255.0f;
	const float SeedG = SeedSRGB.G / 255.0f;
	const float SeedB = SeedSRGB.B / 255.0f;
	const float TolSq = FMath::Square(FMath::Clamp(Settings.ColorWandTolerance, 0.01f, 0.9f)) * 3.0f;

	// Build allowed pixel mask from active material slot (plus shared-atlas sibling slots)
	const bool bMultiShared = SharedBaseColorSlots.Num() > 1;
	TArray<uint8> SlotMask;
	SlotMask.Init(0, Width * Height);
	bool bAnySlotTri = false;
	for (const FIsrionPaintTri& Tri : MeshCache.GetTriangles())
	{
		const bool bSlotOk = bMultiShared ? SharedBaseColorSlots.Contains(Tri.MaterialIndex) : (Tri.MaterialIndex == CurrentSlot.SlotIndex);
		if (!bSlotOk) { continue; }
		bAnySlotTri = true;
		const float MinU = FMath::Min3(Tri.UV[0].X, Tri.UV[1].X, Tri.UV[2].X);
		const float MaxU = FMath::Max3(Tri.UV[0].X, Tri.UV[1].X, Tri.UV[2].X);
		const float MinV = FMath::Min3(Tri.UV[0].Y, Tri.UV[1].Y, Tri.UV[2].Y);
		const float MaxV = FMath::Max3(Tri.UV[0].Y, Tri.UV[1].Y, Tri.UV[2].Y);
		const int32 X0 = FMath::FloorToInt(MinU * Width) - 1;
		const int32 X1 = FMath::CeilToInt(MaxU * Width) + 1;
		const int32 Y0 = FMath::FloorToInt(MinV * Height) - 1;
		const int32 Y1 = FMath::CeilToInt(MaxV * Height) + 1;
		if ((X1 - X0) > Width / 2 || (Y1 - Y0) > Height / 2) { continue; }
		for (int32 RY = Y0; RY <= Y1; ++RY)
		{
			const int32 TY = ((RY % Height) + Height) % Height;
			for (int32 RX = X0; RX <= X1; ++RX)
			{
				const int32 TX = ((RX % Width) + Width) % Width;
				SlotMask[TY * Width + TX] = 1;
			}
		}
	}

	BeginStroke();
	TArray<uint8> Visited;
	Visited.Init(0, Width * Height);
	TArray<int32> Queue;
	Queue.Reserve(4096);

	const int32 SeedIdx = SeedY * Width + SeedX;
	SlotMask[SeedIdx] = 1;
	Visited[SeedIdx] = 1;
	Queue.Add(SeedIdx);

	const float Alpha = FMath::Clamp(Settings.BrushStrength, 0.05f, 1.0f);
	static const int32 DX[4] = { 1, -1, 0, 0 };
	static const int32 DY[4] = { 0, 0, 1, -1 };

	for (int32 q = 0; q < Queue.Num(); ++q)
	{
		const int32 Idx = Queue[q];
		const int32 CX = Idx % Width;
		const int32 CY = Idx / Width;

		if (Settings.bPaintBaseColor)
		{
			const FLinearColor Cur(BaseColorPixels[Idx]);
			BaseColorPixels[Idx] = FMath::Lerp(Cur, Settings.PaintColor, Alpha).ToFColor(true);
		}
		if (Settings.bPaintRoughness)
		{
			RMPixels[Idx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(RMPixels[Idx].G / 255.0f, Settings.TargetRoughness, Alpha) * 255.0f), 0, 255));
		}
		if (Settings.bPaintMetallic)
		{
			RMPixels[Idx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(RMPixels[Idx].B / 255.0f, Settings.TargetMetallic, Alpha) * 255.0f), 0, 255));
		}
		if (Settings.bPaintAO)
		{
			RMPixels[Idx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(RMPixels[Idx].R / 255.0f, Settings.TargetAO, Alpha) * 255.0f), 0, 255));
		}
		if (Settings.bFlattenNormals)
		{
			BindLiveNormalOnActiveMIDs();
			NormalPixels[Idx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[Idx].R, 128.0f, Alpha)), 0, 255));
			NormalPixels[Idx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[Idx].G, 128.0f, Alpha)), 0, 255));
			NormalPixels[Idx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp<float>(NormalPixels[Idx].B, 255.0f, Alpha)), 0, 255));
		}
		ExpandDirtyRect(StrokeDirtyRect, CX, CY);

		for (int32 d = 0; d < 4; ++d)
		{
			const int32 NX = CX + DX[d];
			const int32 NY = CY + DY[d];
			if (NX < 0 || NX >= Width || NY < 0 || NY >= Height) { continue; }
			const int32 NIdx = NY * Width + NX;
			if (Visited[NIdx]) { continue; }
			if (bAnySlotTri && !SlotMask[NIdx]) { continue; }

			const FColor NSRGB = BaseColorPixels[NIdx];
			const float DR = (NSRGB.R / 255.0f) - SeedR;
			const float DG = (NSRGB.G / 255.0f) - SeedG;
			const float DB = (NSRGB.B / 255.0f) - SeedB;
			const float DiffSq = DR * DR + DG * DG + DB * DB;
			if (DiffSq <= TolSq)
			{
				Visited[NIdx] = 1;
				Queue.Add(NIdx);
			}
		}
	}

	EndStroke();
	return Queue.Num() > 0;
}

bool FIsrionTextureCanvas::FillMaterialSlot(const FIsrionPaintMeshCache& MeshCache, const FIsrionMeshPaintBrushSettings& Settings)
{
	if (!HasTextureBuffers())
	{
		return false;
	}
	BeginStroke();
	TSet<int32> Visited;
	if (Settings.bFlattenNormals)
	{
		BindLiveNormalOnActiveMIDs();
	}
	for (const FIsrionPaintTri& Tri : MeshCache.GetTriangles())
	{
		if (Tri.MaterialIndex == CurrentSlot.SlotIndex)
		{
			RasterizeTriangleFlatFill(Tri, Width, Height, Settings, BaseColorPixels, RMPixels, NormalPixels, Visited, StrokeDirtyRect);
		}
	}
	EndStroke();
	return Visited.Num() > 0;
}

// =================================================================================================
// FIsrionTextureCanvas - Hair Mask & Hair Realism Synthesizer & Material Upgrader
// =================================================================================================

int32 FIsrionTextureCanvas::AutoDetectHairMaskByColor(const FIsrionPaintMeshCache& MeshCache, const FVector2D& SeedUV, float ColorTolerance)
{
	if (!HasTextureBuffers())
	{
		return 0;
	}
	const float U = SeedUV.X - FMath::FloorToFloat(static_cast<float>(SeedUV.X));
	const float V = SeedUV.Y - FMath::FloorToFloat(static_cast<float>(SeedUV.Y));
	const int32 SeedX = FMath::Clamp(FMath::FloorToInt(U * Width), 0, Width - 1);
	const int32 SeedY = FMath::Clamp(FMath::FloorToInt(V * Height), 0, Height - 1);
	const FColor SeedSRGB = BackupBaseColor[SeedY * Width + SeedX];
	const float SeedR = SeedSRGB.R / 255.0f;
	const float SeedG = SeedSRGB.G / 255.0f;
	const float SeedB = SeedSRGB.B / 255.0f;
	const float TolSq = FMath::Square(FMath::Clamp(ColorTolerance, 0.02f, 0.6f)) * 3.0f;

	TArray<uint8> Visited;
	Visited.Init(0, Width * Height);
	TArray<int32> Queue;
	Queue.Reserve(4096);
	const int32 SeedIdx = SeedY * Width + SeedX;
	Visited[SeedIdx] = 1;
	Queue.Add(SeedIdx);

	static const int32 DX[4] = { 1, -1, 0, 0 };
	static const int32 DY[4] = { 0, 0, 1, -1 };

	for (int32 q = 0; q < Queue.Num(); ++q)
	{
		const int32 Idx = Queue[q];
		HairMask[Idx] = 255;
		const int32 CX = Idx % Width;
		const int32 CY = Idx / Width;
		for (int32 d = 0; d < 4; ++d)
		{
			const int32 NX = CX + DX[d];
			const int32 NY = CY + DY[d];
			if (NX < 0 || NX >= Width || NY < 0 || NY >= Height) { continue; }
			const int32 NIdx = NY * Width + NX;
			if (Visited[NIdx]) { continue; }
			const FColor NSRGB = BackupBaseColor[NIdx];
			const float DR = (NSRGB.R / 255.0f) - SeedR;
			const float DG = (NSRGB.G / 255.0f) - SeedG;
			const float DB = (NSRGB.B / 255.0f) - SeedB;
			const float DiffSq = DR * DR + DG * DG + DB * DB;
			if (DiffSq <= TolSq)
			{
				Visited[NIdx] = 1;
				Queue.Add(NIdx);
			}
		}
	}
	return Queue.Num();
}

void FIsrionTextureCanvas::ClearHairMask()
{
	FMemory::Memzero(HairMask.GetData(), HairMask.Num());
	if (bShowHairMaskOverlay)
	{
		PushFullBuffersToGPU();
	}
}

int32 FIsrionTextureCanvas::GetHairMaskPixelCount() const
{
	int32 Count = 0;
	for (uint8 M : HairMask)
	{
		if (M > 127) { ++Count; }
	}
	return Count;
}

bool FIsrionTextureCanvas::ApplyHairStudioEffect(const FIsrionPaintMeshCache& MeshCache, const FIsrionHairStudioSettings& Settings, FString& OutMessage)
{
	if (!IsLoaded())
	{
		OutMessage = TEXT("Текстуры или параметры слота не загружены.");
		return false;
	}

	if (bParametricMode)
	{
		auto GradeHairColor = [&](FLinearColor Col) -> FLinearColor
		{
			if (FMath::Abs(Settings.HueShiftDeg) > 0.1f || FMath::Abs(Settings.SaturationScale - 1.0f) > 0.01f || FMath::Abs(Settings.BrightnessOffset) > 0.005f)
			{
				FLinearColor HSV = Col.LinearRGBToHSV();
				HSV.R = FMath::Fmod(HSV.R + Settings.HueShiftDeg + 360.0f, 360.0f);
				HSV.G = FMath::Clamp(HSV.G * Settings.SaturationScale, 0.0f, 1.0f);
				HSV.B = FMath::Clamp(HSV.B + Settings.BrightnessOffset, 0.0f, 1.5f);
				Col = HSV.HSVToLinearRGB();
			}
			Col.A = 1.0f;
			return Col;
		};

		const FLinearColor RootCol = GradeHairColor(Settings.RootColor);
		const FLinearColor MidCol  = GradeHairColor(Settings.MidColor);
		const FLinearColor TipCol  = GradeHairColor(Settings.TipColor);

		bool bHasMidParam = false;
		for (const TPair<FName, FLinearColor>& Pair : CurrentVectorParams)
		{
			const FString P = Pair.Key.ToString().ToLower();
			if (P.Contains(TEXT("mid")) || P.Contains(TEXT("base")) || P.Contains(TEXT("haircolor")))
			{
				bHasMidParam = true;
				break;
			}
		}

		int32 VecUpdated = 0;
		for (TPair<FName, FLinearColor>& Pair : CurrentVectorParams)
		{
			const FString P = Pair.Key.ToString().ToLower();
			if (P.Contains(TEXT("root")))
			{
				Pair.Value = RootCol;
				++VecUpdated;
			}
			else if (P.Contains(TEXT("tip")))
			{
				Pair.Value = bHasMidParam ? TipCol : FMath::Lerp(TipCol, MidCol, 0.35f);
				++VecUpdated;
			}
			else if (P.Contains(TEXT("mid")) || P.Contains(TEXT("base")) || P.Contains(TEXT("hair")) || P.Contains(TEXT("color")) || P.Contains(TEXT("albedo")) || P.Contains(TEXT("tint")))
			{
				Pair.Value = MidCol;
				++VecUpdated;
			}
		}

		int32 ScUpdated = 0;
		for (TPair<FName, float>& Pair : CurrentScalarParams)
		{
			const FString P = Pair.Key.ToString().ToLower();
			if (P.Contains(TEXT("rough")))
			{
				Pair.Value = FMath::Clamp(Settings.HairBaseRoughness, 0.08f, 0.95f);
				++ScUpdated;
			}
			else if (P.Contains(TEXT("scatter")) || P.Contains(TEXT("sheen")) || P.Contains(TEXT("spec")))
			{
				Pair.Value = FMath::Clamp(Settings.HairSpecularSheen * 0.55f, 0.04f, 0.85f);
				++ScUpdated;
			}
		}

		for (const TStrongObjectPtr<UMaterialInstanceDynamic>& MIDPtr : LivePreviewMIDs)
		{
			if (UMaterialInstanceDynamic* MID = MIDPtr.Get())
			{
				for (const TPair<FName, FLinearColor>& Pair : CurrentVectorParams)
				{
					MID->SetVectorParameterValue(Pair.Key, Pair.Value);
				}
				for (const TPair<FName, float>& Pair : CurrentScalarParams)
				{
					MID->SetScalarParameterValue(Pair.Key, Pair.Value);
				}
			}
		}
		if (UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(CurrentSlot.Material.Get()))
		{
			MIC->Modify();
			for (const TPair<FName, FLinearColor>& Pair : CurrentVectorParams)
			{
				MIC->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(Pair.Key), Pair.Value);
			}
			for (const TPair<FName, float>& Pair : CurrentScalarParams)
			{
				MIC->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Pair.Key), Pair.Value);
			}
			MIC->PostEditChange();
			MIC->MarkPackageDirty();
		}
		bHasUncommittedChanges = true;
		OutMessage = FString::Printf(
			TEXT("Параметрический шейдер волос обновлён (%d цв., %d скал. параметров; альфа-маска сохранена). Нажмите «Сохранить (Ctrl+S)»."),
			VecUpdated, ScUpdated);
		return (VecUpdated + ScUpdated) > 0;
	}

	const int32 Total = Width * Height;
	const int32 MaskPixels = GetHairMaskPixelCount();
	if (Settings.bRestrictToHairMask && MaskPixels == 0)
	{
		OutMessage = TEXT("Включено «Только внутри маски волос», но маска пуста! Выделите волосы («Кисть маски» или «Авто-маска») либо снимите галочку для отдельного меша волос.");
		return false;
	}
	const bool bUseMask = Settings.bRestrictToHairMask && MaskPixels > 0;
	bShowHairMaskOverlay = false;

	// Build exact per-texel 3D position & height field via barycentric rasterization (zero triangle seams!)
	TArray<FVector3f> TexelPos3D;
	TArray<float> TexelNormZ;
	TArray<uint8> TexelTouched;
	TexelPos3D.Init(FVector3f::ZeroVector, Total);
	TexelNormZ.Init(0.5f, Total);
	TexelTouched.Init(0, Total);

	FBox3f HairBox(ForceInit);
	for (const FIsrionPaintTri& Tri : MeshCache.GetTriangles())
	{
		if (Tri.MaterialIndex != CurrentSlot.SlotIndex)
		{
			continue;
		}
		const float MinU = FMath::Min3(Tri.UV[0].X, Tri.UV[1].X, Tri.UV[2].X);
		const float MaxU = FMath::Max3(Tri.UV[0].X, Tri.UV[1].X, Tri.UV[2].X);
		const float MinV = FMath::Min3(Tri.UV[0].Y, Tri.UV[1].Y, Tri.UV[2].Y);
		const float MaxV = FMath::Max3(Tri.UV[0].Y, Tri.UV[1].Y, Tri.UV[2].Y);
		const int32 X0 = FMath::FloorToInt(MinU * Width) - 1;
		const int32 X1 = FMath::CeilToInt(MaxU * Width) + 1;
		const int32 Y0 = FMath::FloorToInt(MinV * Height) - 1;
		const int32 Y1 = FMath::CeilToInt(MaxV * Height) + 1;
		if ((X1 - X0) > Width / 2 || (Y1 - Y0) > Height / 2) { continue; }

		const FVector2f A = Tri.UV[0];
		const FVector2f B = Tri.UV[1];
		const FVector2f C = Tri.UV[2];
		const FVector2f V0 = B - A;
		const FVector2f V1 = C - A;
		const float Denom = V0.X * V1.Y - V1.X * V0.Y;
		if (FMath::Abs(Denom) < 1e-8f) { continue; }
		const float InvDenom = 1.0f / Denom;
		const float TexelEps = 1.5f / static_cast<float>(FMath::Min(Width, Height));

		for (int32 RY = Y0; RY <= Y1; ++RY)
		{
			const int32 TY = ((RY % Height) + Height) % Height;
			const float VC = (RY + 0.5f) / static_cast<float>(Height);
			for (int32 RX = X0; RX <= X1; ++RX)
			{
				const int32 TX = ((RX % Width) + Width) % Width;
				const float UC = (RX + 0.5f) / static_cast<float>(Width);
				const FVector2f V2(UC - A.X, VC - A.Y);
				const float BU = (V2.X * V1.Y - V1.X * V2.Y) * InvDenom;
				const float BV = (V0.X * V2.Y - V2.X * V0.Y) * InvDenom;
				const float BW = 1.0f - BU - BV;
				if (BU < -TexelEps || BV < -TexelEps || BW < -TexelEps) { continue; }

				const float CU = FMath::Clamp(BU, 0.0f, 1.0f);
				const float CV = FMath::Clamp(BV, 0.0f, 1.0f - CU);
				const float CW = 1.0f - CU - CV;
				const FVector3f P3D = Tri.Pos[0] * CW + Tri.Pos[1] * CU + Tri.Pos[2] * CV;
				const int32 Idx = TY * Width + TX;
				TexelPos3D[Idx] = P3D;
				TexelTouched[Idx] = 1;
				HairBox += P3D;
			}
		}
	}

	const float MinZ = HairBox.IsValid ? HairBox.Min.Z : MeshCache.GetBounds().Min.Z;
	const float SpanZ = FMath::Max(1.0f, (HairBox.IsValid ? HairBox.Max.Z : MeshCache.GetBounds().Max.Z) - MinZ);
	const FVector2f HeadCenterXY = HairBox.IsValid
		? FVector2f((HairBox.Min.X + HairBox.Max.X) * 0.5f, (HairBox.Min.Y + HairBox.Max.Y) * 0.5f)
		: FVector2f(0.0f, 0.0f);

	BeginStroke();
	StrokeDirtyRect = FIntRect(0, 0, Width, Height);

	int32 ModifiedCount = 0;
	const float Freq = FMath::Clamp(Settings.StrandFrequency, 20.0f, 800.0f);
	const float CylFreq = Freq * 0.14f;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		for (int32 X = 0; X < Width; ++X)
		{
			const int32 Idx = Y * Width + X;
			if (!TexelTouched[Idx]) { continue; }
			if (bUseMask && HairMask[Idx] < 128) { continue; }

			const FVector3f P3D = TexelPos3D[Idx];
			const float Height01 = FMath::Clamp((P3D.Z - MinZ) / SpanZ, 0.0f, 1.0f);

			// Seamless 3D directional strand coordinates (continuous across all triangles and UV seams!)
			float CoordA = 0.0f;
			float CoordB = 0.0f;
			float FlowZ = P3D.Z * 0.045f;
			if (Settings.bUseWorldGravityFlow)
			{
				const FVector2f RelXY = FVector2f(P3D.X - HeadCenterXY.X, P3D.Y - HeadCenterXY.Y);
				const FVector2f DirXY = RelXY.GetSafeNormal();
				const float Wave = FMath::Sin(P3D.Z * 0.16f) * 0.04f;
				CoordA = (DirXY.X + Wave) * CylFreq + P3D.X * 0.12f;
				CoordB = (DirXY.Y - Wave) * CylFreq + P3D.Y * 0.12f;
			}
			else
			{
				CoordA = (static_cast<float>(X) / Width) * Freq;
				CoordB = (static_cast<float>(Y) / Height) * 12.0f;
				FlowZ = CoordB;
			}

			const float MacroStrand = IsrionCanvasHelpers::ValueNoise2D(CoordA * 0.25f, CoordB * 0.25f + FlowZ * 0.35f);
			const float FineHair    = IsrionCanvasHelpers::ValueNoise2D(CoordA,         CoordB         + FlowZ * 0.55f);
			const float MicroHair   = IsrionCanvasHelpers::ValueNoise2D(CoordA * 2.2f,  CoordB * 2.2f  + FlowZ * 0.85f);
			const float StrandSignal = MacroStrand * 0.30f + FineHair * 0.48f + MicroHair * 0.22f; // 0..1

			// Root -> Mid -> Tip vertical gradient using exact 3D height
			const float RootW = FMath::Clamp((Height01 - (1.0f - Settings.RootExtent)) / FMath::Max(0.05f, Settings.RootExtent), 0.0f, 1.0f);
			const float TipW = FMath::Clamp((Settings.TipExtent - Height01) / FMath::Max(0.05f, Settings.TipExtent), 0.0f, 1.0f);
			FLinearColor HairCol = FMath::Lerp(Settings.MidColor, Settings.RootColor, RootW);
			HairCol = FMath::Lerp(HairCol, Settings.TipColor, TipW);

			// Hue / Saturation / Brightness grading
			if (FMath::Abs(Settings.HueShiftDeg) > 0.1f || FMath::Abs(Settings.SaturationScale - 1.0f) > 0.01f || FMath::Abs(Settings.BrightnessOffset) > 0.005f)
			{
				FLinearColor HSV = HairCol.LinearRGBToHSV();
				HSV.R = FMath::Fmod(HSV.R + Settings.HueShiftDeg + 360.0f, 360.0f);
				HSV.G = FMath::Clamp(HSV.G * Settings.SaturationScale, 0.0f, 1.0f);
				HSV.B = FMath::Clamp(HSV.B + Settings.BrightnessOffset, 0.0f, 1.5f);
				HairCol = HSV.HSVToLinearRGB();
			}

			// Preserve subtle ambient occlusion/folds from original Tripo BaseColor
			const FLinearColor OrigBC(BackupBaseColor[Idx]);
			const float OrigLum = FMath::Clamp(OrigBC.GetLuminance(), 0.005f, 1.0f);
			const float ShadingFactor = FMath::Lerp(1.0f, FMath::Clamp(OrigLum / 0.10f, 0.55f, 1.35f), Settings.PreserveOriginalShading);

			// Strand color contrast + warm/cool micro variation
			const float CenteredStrand = (StrandSignal - 0.5f) * 2.0f; // -1..1
			const float FiberBoost = 1.0f + CenteredStrand * Settings.StrandContrast;
			const float VarShift = (MacroStrand - 0.5f) * Settings.StrandColorVariation;

			// Kajiya-Kay-inspired specular sheen band across mid-crown
			const float BandDist = FMath::Abs(Height01 - Settings.HairSheenBandHeight);
			const float SheenBand = FMath::Exp(-FMath::Square(BandDist / 0.16f));
			const float SheenContribution = Settings.HairSpecularSheen * SheenBand * FMath::Clamp(FineHair * 1.25f, 0.0f, 1.0f) * 0.09f;

			FLinearColor FinalBC(
				FMath::Max(0.0f, HairCol.R * ShadingFactor * FiberBoost * (1.0f + VarShift) + SheenContribution),
				FMath::Max(0.0f, HairCol.G * ShadingFactor * FiberBoost + SheenContribution * 0.96f),
				FMath::Max(0.0f, HairCol.B * ShadingFactor * FiberBoost * (1.0f - VarShift * 0.5f) + SheenContribution * 0.90f),
				1.0f);
			FColor OutHairColor = FinalBC.ToFColor(true);
			OutHairColor.A = BackupBaseColor[Idx].A; // Never clobber RGBA alpha mask on textured hair cards!
			BaseColorPixels[Idx] = OutHairColor;

			// Update Roughness (glossy hair instead of matte clay!) & remove accidental metallic
			const float Rough = FMath::Clamp(
				Settings.HairBaseRoughness - CenteredStrand * Settings.HairRoughnessVariation * 0.5f - SheenBand * 0.05f,
				0.10f, 0.92f);
			RMPixels[Idx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Rough * 255.0f), 0, 255));
			RMPixels[Idx].B = 0; // Dielectric hair
			RMPixels[Idx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(0.75f, 1.0f, StrandSignal) * 255.0f), 0, 255));

			// Synthesize micro-strand tangent Normal grooves
			if (Settings.NormalStrandStrength > 0.01f)
			{
				const float NextHairX = IsrionCanvasHelpers::ValueNoise2D(CoordA + 0.18f, CoordB + FlowZ * 0.55f);
				const float NextHairY = IsrionCanvasHelpers::ValueNoise2D(CoordA, CoordB + 0.18f + FlowZ * 0.55f);
				const float dX = (NextHairX - FineHair) * 4.5f * Settings.NormalStrandStrength;
				const float dY = (NextHairY - FineHair) * 4.5f * Settings.NormalStrandStrength;

				const FVector3f OrigN(
					(BackupNormal[Idx].R / 255.0f) * 2.0f - 1.0f,
					(BackupNormal[Idx].G / 255.0f) * 2.0f - 1.0f,
					(BackupNormal[Idx].B / 255.0f) * 2.0f - 1.0f);
				const FVector3f HairN = (OrigN + FVector3f(dX, dY, 0.0f)).GetSafeNormal();
				NormalPixels[Idx].R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt((HairN.X * 0.5f + 0.5f) * 255.0f), 0, 255));
				NormalPixels[Idx].G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt((HairN.Y * 0.5f + 0.5f) * 255.0f), 0, 255));
				NormalPixels[Idx].B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt((HairN.Z * 0.5f + 0.5f) * 255.0f), 0, 255));
			}

			++ModifiedCount;
		}
	}

	if (Settings.NormalStrandStrength > 0.01f && ModifiedCount > 0)
	{
		BindLiveNormalOnActiveMIDs();
	}
	EndStroke();

	OutMessage = FString::Printf(TEXT("Синтез волос применён к %d пикселям (глянец=%.2f, частота=%.0f, 3D-поток=%s)."),
		ModifiedCount, Settings.HairBaseRoughness, Settings.StrandFrequency,
		Settings.bUseWorldGravityFlow ? TEXT("Да") : TEXT("UV-V"));
	return ModifiedCount > 0;
}

bool FIsrionTextureCanvas::ResetHairToBackup(FString& OutMessage)
{
	if (bParametricMode)
	{
		CurrentVectorParams = BackupVectorParams;
		CurrentScalarParams = BackupScalarParams;
		for (const TStrongObjectPtr<UMaterialInstanceDynamic>& MIDPtr : LivePreviewMIDs)
		{
			if (UMaterialInstanceDynamic* MID = MIDPtr.Get())
			{
				for (const TPair<FName, FLinearColor>& Pair : CurrentVectorParams)
				{
					MID->SetVectorParameterValue(Pair.Key, Pair.Value);
				}
				for (const TPair<FName, float>& Pair : CurrentScalarParams)
				{
					MID->SetScalarParameterValue(Pair.Key, Pair.Value);
				}
			}
		}
		if (UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(CurrentSlot.Material.Get()))
		{
			MIC->Modify();
			for (const TPair<FName, FLinearColor>& Pair : CurrentVectorParams)
			{
				MIC->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(Pair.Key), Pair.Value);
			}
			for (const TPair<FName, float>& Pair : CurrentScalarParams)
			{
				MIC->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Pair.Key), Pair.Value);
			}
			MIC->PostEditChange();
			MIC->MarkPackageDirty();
		}
		bHasUncommittedChanges = true;
		OutMessage = TEXT("Параметры шейдера волос сброшены к состоянию загрузки.");
		return true;
	}
	if (!HasTextureBuffers() || BackupBaseColor.Num() != BaseColorPixels.Num())
	{
		OutMessage = TEXT("Нет бэкапа в текущей сессии.");
		return false;
	}
	BeginStroke();
	StrokeDirtyRect = FIntRect(0, 0, Width, Height);
	BaseColorPixels = BackupBaseColor;
	RMPixels = BackupRM;
	NormalPixels = BackupNormal;
	EndStroke();
	OutMessage = TEXT("Волосы и текстуры сброшены к состоянию загрузки/бэкапа.");
	return true;
}

UMaterialInterface* FIsrionTextureCanvas::UpgradeToRealisticHairMaterial(UObject* MeshAsset, int32 SlotIndex, FString& OutMessage)
{
	if (!MeshAsset || !IsLoaded())
	{
		OutMessage = TEXT("Не задан меш или текстуры не загружены.");
		return nullptr;
	}
	if (bParametricMode || (CurrentSlot.Material.IsValid() && CurrentSlot.Material->GetBlendMode() != BLEND_Opaque))
	{
		OutMessage = TEXT("Слот уже использует масочный/прозрачный шейдер волос — замена на M_IsrionHair_Master отключена, чтобы сохранить альфа-маску. Используйте кнопку «Применить реализм волос»!");
		return nullptr;
	}

	const FString MasterPkgPath = TEXT("/Game/IsrionMeshPaint/Materials/M_IsrionHair_Master");
	UTexture2D* DefaultColorTex = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	UTexture2D* DefaultNormalTex = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultNormal.DefaultNormal"));
	if (!DefaultNormalTex) { DefaultNormalTex = DefaultColorTex; }

	UMaterial* MasterMat = LoadObject<UMaterial>(nullptr, *(MasterPkgPath + TEXT(".M_IsrionHair_Master")));
	if (MasterMat)
	{
		// Auto-repair legacy M_IsrionHair_Master created without default textures on sample parameters
		bool bRepaired = false;
		for (UMaterialExpression* Expr : MasterMat->GetExpressions())
		{
			if (UMaterialExpressionTextureSampleParameter2D* TP = Cast<UMaterialExpressionTextureSampleParameter2D>(Expr))
			{
				if (!TP->Texture)
				{
					TP->Texture = (TP->SamplerType == SAMPLERTYPE_Normal) ? DefaultNormalTex : DefaultColorTex;
					bRepaired = true;
				}
			}
		}
		if (bRepaired)
		{
			MasterMat->PreEditChange(nullptr);
			MasterMat->PostEditChange();
			IsrionCanvasHelpers::SavePackageToDisk(MasterMat->GetOutermost(), MasterMat);
		}
	}
	if (!MasterMat)
	{
		UPackage* MasterPkg = CreatePackage(*MasterPkgPath);
		UMaterialFactoryNew* MatFactory = NewObject<UMaterialFactoryNew>();
		MasterMat = Cast<UMaterial>(MatFactory->FactoryCreateNew(
			UMaterial::StaticClass(), MasterPkg, TEXT("M_IsrionHair_Master"),
			RF_Public | RF_Standalone, nullptr, GWarn));
		if (MasterMat)
		{
			MasterMat->TwoSided = 1;
			bool bNeedsUsageRecompile = false;
			MasterMat->SetMaterialUsage(bNeedsUsageRecompile, MATUSAGE_SkeletalMesh);

			auto MakeTexParam = [&](FName ParamName, EMaterialSamplerType SamplerType, UTexture2D* DefaultTex, int32 PosY) -> UMaterialExpressionTextureSampleParameter2D*
			{
				UMaterialExpressionTextureSampleParameter2D* Expr = NewObject<UMaterialExpressionTextureSampleParameter2D>(MasterMat);
				Expr->ParameterName = ParamName;
				Expr->SamplerType = SamplerType;
				Expr->Texture = DefaultTex;
				Expr->MaterialExpressionEditorX = -600;
				Expr->MaterialExpressionEditorY = PosY;
				MasterMat->GetExpressionCollection().AddExpression(Expr);
				return Expr;
			};
			auto MakeScalarParam = [&](FName ParamName, float DefaultVal, int32 PosX, int32 PosY) -> UMaterialExpressionScalarParameter*
			{
				UMaterialExpressionScalarParameter* Expr = NewObject<UMaterialExpressionScalarParameter>(MasterMat);
				Expr->ParameterName = ParamName;
				Expr->DefaultValue = DefaultVal;
				Expr->MaterialExpressionEditorX = PosX;
				Expr->MaterialExpressionEditorY = PosY;
				MasterMat->GetExpressionCollection().AddExpression(Expr);
				return Expr;
			};

			UMaterialExpressionTextureSampleParameter2D* BCExpr = MakeTexParam(TEXT("BaseColorMap"), SAMPLERTYPE_Color, DefaultColorTex, -200);
			UMaterialExpressionTextureSampleParameter2D* RMExpr = MakeTexParam(TEXT("RMMap"), SAMPLERTYPE_LinearColor, DefaultColorTex, 80);
			UMaterialExpressionTextureSampleParameter2D* NormExpr = MakeTexParam(TEXT("NormalMap"), SAMPLERTYPE_Normal, DefaultNormalTex, 340);

			UMaterialExpressionVectorParameter* TintExpr = NewObject<UMaterialExpressionVectorParameter>(MasterMat);
			TintExpr->ParameterName = TEXT("HairTint");
			TintExpr->DefaultValue = FLinearColor::White;
			TintExpr->MaterialExpressionEditorX = -600;
			TintExpr->MaterialExpressionEditorY = -400;
			MasterMat->GetExpressionCollection().AddExpression(TintExpr);

			UMaterialExpressionMultiply* MulBC = NewObject<UMaterialExpressionMultiply>(MasterMat);
			MulBC->A.Connect(0, BCExpr);
			MulBC->B.Connect(0, TintExpr);
			MulBC->MaterialExpressionEditorX = -250;
			MulBC->MaterialExpressionEditorY = -240;
			MasterMat->GetExpressionCollection().AddExpression(MulBC);

			UMaterialExpressionScalarParameter* RoughScaleExpr = MakeScalarParam(TEXT("RoughnessScale"), 0.85f, -550, 220);
			UMaterialExpressionMultiply* MulRough = NewObject<UMaterialExpressionMultiply>(MasterMat);
			MulRough->A.Connect(2, RMExpr); // Green = Roughness
			MulRough->B.Connect(0, RoughScaleExpr);
			MulRough->MaterialExpressionEditorX = -250;
			MulRough->MaterialExpressionEditorY = 100;
			MasterMat->GetExpressionCollection().AddExpression(MulRough);

			UMaterialExpressionScalarParameter* SpecExpr = MakeScalarParam(TEXT("Specular"), 0.62f, -250, 220);
			UMaterialExpressionScalarParameter* AnisoExpr = MakeScalarParam(TEXT("Anisotropy"), 0.72f, -250, 300);

			UMaterialEditorOnlyData* EdData = MasterMat->GetEditorOnlyData();
			EdData->BaseColor.Connect(0, MulBC);
			EdData->Roughness.Connect(0, MulRough);
			EdData->Metallic.Connect(3, RMExpr);         // Blue = Metallic
			EdData->AmbientOcclusion.Connect(1, RMExpr); // Red = AO
			EdData->Normal.Connect(0, NormExpr);
			EdData->Specular.Connect(0, SpecExpr);
			EdData->Anisotropy.Connect(0, AnisoExpr);

			MasterMat->PreEditChange(nullptr);
			MasterMat->PostEditChange();
			IsrionCanvasHelpers::SavePackageToDisk(MasterPkg, MasterMat);
		}
	}

	if (!MasterMat)
	{
		OutMessage = TEXT("Не удалось создать мастер-материал M_IsrionHair_Master.");
		return nullptr;
	}

	const FString MeshPkgPath = FPackageName::GetLongPackagePath(MeshAsset->GetOutermost()->GetName());
	const FString MIName = IsrionCanvasHelpers::ResolveUniqueAssetName(MeshPkgPath, FString::Printf(TEXT("MI_%s_HairRealism"), *MeshAsset->GetName()));
	UPackage* MIPkg = CreatePackage(*FPaths::Combine(MeshPkgPath, MIName));
	UMaterialInstanceConstantFactoryNew* MIFactory = NewObject<UMaterialInstanceConstantFactoryNew>();
	MIFactory->InitialParent = MasterMat;
	UMaterialInstanceConstant* NewMI = NewObject<UMaterialInstanceConstant>(MIPkg, *MIName, RF_Public | RF_Standalone);
	if (NewMI)
	{
		NewMI->SetParentEditorOnly(MasterMat);
		if (CurrentSlot.BaseColorTex.IsValid()) { NewMI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("BaseColorMap")), CurrentSlot.BaseColorTex.Get()); }
		if (CurrentSlot.RMTex.IsValid())        { NewMI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("RMMap")), CurrentSlot.RMTex.Get()); }
		if (CurrentSlot.NormalTex.IsValid())    { NewMI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("NormalMap")), CurrentSlot.NormalTex.Get()); }
		NewMI->PostEditChange();
		IsrionCanvasHelpers::SavePackageToDisk(MIPkg, NewMI);

		if (UStaticMesh* SM = Cast<UStaticMesh>(MeshAsset))
		{
			if (SM->GetStaticMaterials().IsValidIndex(SlotIndex))
			{
				SM->Modify();
				SM->GetStaticMaterials()[SlotIndex].MaterialInterface = NewMI;
				SM->PostEditChange();
				IsrionCanvasHelpers::SavePackageToDisk(SM->GetOutermost(), SM);
			}
		}
		else if (USkeletalMesh* SKM = Cast<USkeletalMesh>(MeshAsset))
		{
			if (SKM->GetMaterials().IsValidIndex(SlotIndex))
			{
				SKM->Modify();
				SKM->GetMaterials()[SlotIndex].MaterialInterface = NewMI;
				SKM->PostEditChange();
				IsrionCanvasHelpers::SavePackageToDisk(SKM->GetOutermost(), SKM);
			}
		}

		CurrentSlot.Material = NewMI;
		CurrentSlot.BaseColorParamName = TEXT("BaseColorMap");
		CurrentSlot.RMParamName = TEXT("RMMap");
		CurrentSlot.NormalParamName = TEXT("NormalMap");
		if (UMeshComponent* Comp = AttachedPreviewComp.Get())
		{
			TArray<FIsrionMaterialSlotTextures> SingleSlot;
			SingleSlot.Add(CurrentSlot);
			AttachLivePreviewToComponent(Comp, SingleSlot);
		}
		OutMessage = FString::Printf(TEXT("Назначен анизотропный шейдер волос: %s"), *NewMI->GetName());
	}
	return NewMI;
}

bool FIsrionTextureCanvas::SaveDebugPreviewPNG(const FString& FilePath, int32 ChannelIndex) const
{
	if (!HasTextureBuffers())
	{
		return false;
	}
	const TArray<FColor>* Src = &BaseColorPixels;
	if (ChannelIndex == 1) { Src = &RMPixels; }
	else if (ChannelIndex == 2) { Src = &NormalPixels; }

	FImageView ImgView(const_cast<FColor*>(Src->GetData()), Width, Height, 1, ERawImageFormat::BGRA8,
		(ChannelIndex == 0) ? EGammaSpace::sRGB : EGammaSpace::Linear);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	return FImageUtils::SaveImageByExtension(*FilePath, ImgView);
}
