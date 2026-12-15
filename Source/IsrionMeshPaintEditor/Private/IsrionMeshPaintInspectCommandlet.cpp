// Copyright (c) 2026 Isrion Team. All Rights Reserved.

#include "IsrionMeshPaintInspectCommandlet.h"
#include "IsrionTextureCanvas.h"
#include "IsrionMeshPaintDataTypes.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "EditorReimportHandler.h"
#include "EditorFramework/AssetImportData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "MeshDescription.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

UIsrionMeshPaintInspectCommandlet::UIsrionMeshPaintInspectCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UIsrionMeshPaintInspectCommandlet::Main(const FString& Params)
{
	// Optional helper mode: strip sticking-out 3D eyelash plates directly inside SkeletalMesh LOD0 MeshDescription
	// (preserves Skeleton, SkinWeights, PhysicsAsset/Ragdoll, Chaos Cloth assets, and Material Slots 100% intact!)
	FString StripSKMPath;
	if (FParse::Value(*Params, TEXT("-StripEyelashPlatesSKM="), StripSKMPath))
	{
		USkeletalMesh* SKM = LoadObject<USkeletalMesh>(nullptr, *StripSKMPath);
		if (!SKM)
		{
			UE_LOG(LogTemp, Error, TEXT("[StripEyelashes] FAIL: Cannot load SkeletalMesh %s"), *StripSKMPath);
			return 20;
		}
		FMeshDescription* MD = SKM->GetMeshDescription(0);
		if (!MD)
		{
			UE_LOG(LogTemp, Error, TEXT("[StripEyelashes] FAIL: SkeletalMesh has no LOD0 MeshDescription"));
			return 21;
		}

		const int32 PrePolys = MD->Polygons().Num();
		const int32 PreVerts = MD->Vertices().Num();
		const int32 PreCloth = SKM->GetMeshClothingAssets().Num();
		const FString PrePA = SKM->GetPhysicsAsset() ? SKM->GetPhysicsAsset()->GetName() : TEXT("None");
		const FString PreSkel = SKM->GetSkeleton() ? SKM->GetSkeleton()->GetName() : TEXT("None");

		TVertexAttributesConstRef<FVector3f> Positions = MD->GetVertexPositions();
		TArray<FPolygonID> PolysToDelete;
		const int32 PreTris = MD->Triangles().Num();

		auto DumpFaceRegionObj = [](const FMeshDescription* SrcMD, const FString& OutPath)
		{
			if (!SrcMD || OutPath.IsEmpty()) { return; }
			TVertexAttributesConstRef<FVector3f> SrcPos = SrcMD->GetVertexPositions();
			TVertexInstanceAttributesConstRef<FVector2f> SrcUVs = SrcMD->VertexInstanceAttributes().GetAttributesRef<FVector2f>(FName(TEXT("TextureCoordinate")));
			const bool bHasUVs = SrcUVs.IsValid();

			FString ObjText;
			ObjText.Reserve(512 * 1024);
			FString PidText;
			PidText.Reserve(64 * 1024);
			TMap<int32, int32> VertToObjIdx;
			TMap<int32, int32> VIToUVIdx;
			int32 NextVIdx = 1;
			int32 NextUVIdx = 1;
			struct FObjFace { int32 V[3]; int32 UV[3]; int32 PID; };
			TArray<FObjFace> ObjFaces;

			for (const FPolygonID PID : SrcMD->Polygons().GetElementIDs())
			{
				for (const FTriangleID TID : SrcMD->GetPolygonTriangles(PID))
				{
					const TArrayView<const FVertexInstanceID> TVIs = SrcMD->GetTriangleVertexInstances(TID);
					if (TVIs.Num() < 3) { continue; }
					const FVertexID V0 = SrcMD->GetVertexInstanceVertex(TVIs[0]);
					const FVertexID V1 = SrcMD->GetVertexInstanceVertex(TVIs[1]);
					const FVertexID V2 = SrcMD->GetVertexInstanceVertex(TVIs[2]);
					const FVector3f P0 = SrcPos[V0];
					const FVector3f P1 = SrcPos[V1];
					const FVector3f P2 = SrcPos[V2];
					if (FMath::Max3(P0.Z, P1.Z, P2.Z) < 148.0f) { continue; }
					auto GetOrAddV = [&](FVertexID VID, const FVector3f& P) -> int32
					{
						if (int32* Found = VertToObjIdx.Find(VID.GetValue())) { return *Found; }
						const int32 Idx = NextVIdx++;
						VertToObjIdx.Add(VID.GetValue(), Idx);
						ObjText += FString::Printf(TEXT("v %.6f %.6f %.6f\n"), P.X * 0.01f, -P.Y * 0.01f, P.Z * 0.01f);
						return Idx;
					};
					auto GetOrAddUV = [&](FVertexInstanceID VI) -> int32
					{
						if (!bHasUVs) { return 0; }
						if (int32* Found = VIToUVIdx.Find(VI.GetValue())) { return *Found; }
						const int32 Idx = NextUVIdx++;
						VIToUVIdx.Add(VI.GetValue(), Idx);
						const FVector2f UV = SrcUVs.Get(VI, 0);
						ObjText += FString::Printf(TEXT("vt %.6f %.6f\n"), UV.X, 1.0f - UV.Y);
						return Idx;
					};
					FObjFace Face;
					Face.V[0] = GetOrAddV(V0, P0); Face.V[1] = GetOrAddV(V1, P1); Face.V[2] = GetOrAddV(V2, P2);
					Face.UV[0] = GetOrAddUV(TVIs[0]); Face.UV[1] = GetOrAddUV(TVIs[1]); Face.UV[2] = GetOrAddUV(TVIs[2]);
					Face.PID = PID.GetValue();
					ObjFaces.Add(Face);
				}
			}
			for (const FObjFace& F : ObjFaces)
			{
				if (bHasUVs)
				{
					ObjText += FString::Printf(TEXT("f %d/%d %d/%d %d/%d\n"), F.V[0], F.UV[0], F.V[1], F.UV[1], F.V[2], F.UV[2]);
				}
				else
				{
					ObjText += FString::Printf(TEXT("f %d %d %d\n"), F.V[0], F.V[1], F.V[2]);
				}
				PidText += FString::Printf(TEXT("%d\n"), F.PID);
			}
			FFileHelper::SaveStringToFile(ObjText, *OutPath);
			FFileHelper::SaveStringToFile(PidText, *(OutPath + TEXT(".pids.txt")));
			UE_LOG(LogTemp, Display, TEXT("[StripEyelashes] Dumped face OBJ (%d verts, %d tris, UVs=%d) -> %s"), NextVIdx - 1, ObjFaces.Num(), bHasUVs ? 1 : 0, *OutPath);
		};

		FString PolyIDsFile;
		FString LashTrisFile;
		FString CentroidsFile;
		if (FParse::Value(*Params, TEXT("-PolyIDsFile="), PolyIDsFile))
		{
			TArray<FString> Lines;
			if (!FFileHelper::LoadFileToStringArray(Lines, *PolyIDsFile))
			{
				UE_LOG(LogTemp, Error, TEXT("[StripEyelashes] FAIL: Cannot read PolyIDs file %s"), *PolyIDsFile);
				return 25;
			}
			TSet<int32> UniquePids;
			for (const FString& Line : Lines)
			{
				const FString Trimmed = Line.TrimStartAndEnd();
				if (Trimmed.IsEmpty()) { continue; }
				const int32 PidVal = FCString::Atoi(*Trimmed);
				const FPolygonID PID(PidVal);
				if (MD->IsPolygonValid(PID) && !UniquePids.Contains(PidVal))
				{
					UniquePids.Add(PidVal);
					PolysToDelete.Add(PID);
				}
			}
			UE_LOG(LogTemp, Display, TEXT("[StripEyelashes] Loaded %d unique valid PolygonIDs from %s"), PolysToDelete.Num(), *PolyIDsFile);
		}
		else if (FParse::Value(*Params, TEXT("-LashTrisFile="), LashTrisFile))
		{
			TArray<FString> Lines;
			if (!FFileHelper::LoadFileToStringArray(Lines, *LashTrisFile))
			{
				UE_LOG(LogTemp, Error, TEXT("[StripEyelashes] FAIL: Cannot read lash tris file %s"), *LashTrisFile);
				return 25;
			}
			struct FTargetTri { FVector3f V[3]; bool bMatched = false; };
			TArray<FTargetTri> TargetTris;
			TargetTris.Reserve(Lines.Num());
			for (const FString& Line : Lines)
			{
				TArray<FString> Parts;
				Line.TrimStartAndEnd().ParseIntoArrayWS(Parts);
				if (Parts.Num() >= 9)
				{
					FTargetTri T;
					T.V[0] = FVector3f(FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]));
					T.V[1] = FVector3f(FCString::Atof(*Parts[3]), FCString::Atof(*Parts[4]), FCString::Atof(*Parts[5]));
					T.V[2] = FVector3f(FCString::Atof(*Parts[6]), FCString::Atof(*Parts[7]), FCString::Atof(*Parts[8]));
					TargetTris.Add(T);
				}
			}

			// Exact diagonal-invariant 3-vertex subset match: a polygon (tri or quad) is an eyelash face
			// iff all 3 vertices of any target eyelash triangle are contained in the polygon's vertex set.
			constexpr float VertTolSq = 0.04f * 0.04f;
			int32 DeletedTrisEst = 0;
			for (const FPolygonID PID : MD->Polygons().GetElementIDs())
			{
				TArray<FVector3f, TInlineAllocator<8>> PolyVerts;
				FVector3f PolySum = FVector3f::ZeroVector;
				for (const FTriangleID TID : MD->GetPolygonTriangles(PID))
				{
					const TArrayView<const FVertexInstanceID> TVIs = MD->GetTriangleVertexInstances(TID);
					for (const FVertexInstanceID VID : TVIs)
					{
						const FVector3f P = Positions[MD->GetVertexInstanceVertex(VID)];
						bool bDup = false;
						for (const FVector3f& Existing : PolyVerts)
						{
							if (FVector3f::DistSquared(Existing, P) < 1e-6f) { bDup = true; break; }
						}
						if (!bDup)
						{
							PolyVerts.Add(P);
							PolySum += P;
						}
					}
				}
				if (PolyVerts.Num() < 3) { continue; }
				const FVector3f PC = PolySum / static_cast<float>(PolyVerts.Num());
				if (PC.Z < 155.0f || PC.Z > 165.0f || FMath::Abs(PC.X) > 7.0f || FMath::Abs(PC.Y) < 6.0f)
				{
					continue;
				}

				bool bDeletePoly = false;
				for (FTargetTri& T : TargetTris)
				{
					auto MatchesSet = [&](float YSign) -> bool
					{
						for (int32 k = 0; k < 3; ++k)
						{
							const FVector3f TargetP(T.V[k].X, T.V[k].Y * YSign, T.V[k].Z);
							bool bFound = false;
							for (const FVector3f& PV : PolyVerts)
							{
								if (FVector3f::DistSquared(PV, TargetP) <= VertTolSq)
								{
									bFound = true;
									break;
								}
							}
							if (!bFound) { return false; }
						}
						return true;
					};
					if (MatchesSet(1.0f) || MatchesSet(-1.0f))
					{
						T.bMatched = true;
						bDeletePoly = true;
					}
				}
				if (bDeletePoly)
				{
					PolysToDelete.Add(PID);
					DeletedTrisEst += MD->GetPolygonTriangles(PID).Num();
				}
			}

			int32 MatchedTargets = 0;
			for (const FTargetTri& T : TargetTris) { if (T.bMatched) { ++MatchedTargets; } }
			UE_LOG(LogTemp, Display, TEXT("[StripEyelashes] Loaded %d target tris -> matched %d/%d target tris across %d polygons (%d LOD0 tris)"),
				TargetTris.Num(), MatchedTargets, TargetTris.Num(), PolysToDelete.Num(), DeletedTrisEst);
		}
		else if (FParse::Value(*Params, TEXT("-PolyCentroidsFile="), CentroidsFile))
		{
			TArray<FString> Lines;
			if (!FFileHelper::LoadFileToStringArray(Lines, *CentroidsFile))
			{
				UE_LOG(LogTemp, Error, TEXT("[StripEyelashes] FAIL: Cannot read centroids file %s"), *CentroidsFile);
				return 25;
			}
			TArray<FVector3f> TargetCentroids;
			TargetCentroids.Reserve(Lines.Num());
			for (const FString& Line : Lines)
			{
				TArray<FString> Parts;
				Line.TrimStartAndEnd().ParseIntoArrayWS(Parts);
				if (Parts.Num() >= 3)
				{
					TargetCentroids.Add(FVector3f(FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2])));
				}
			}

			// Match exact target triangles inside each LOD0 polygon (handles both tris and quads cleanly!)
			constexpr float MatchDistSq = 0.08f * 0.08f;
			int32 MatchedTris = 0;
			for (const FPolygonID PID : MD->Polygons().GetElementIDs())
			{
				bool bDeletePoly = false;
				for (const FTriangleID TID : MD->GetPolygonTriangles(PID))
				{
					const TArrayView<const FVertexInstanceID> TVIs = MD->GetTriangleVertexInstances(TID);
					if (TVIs.Num() < 3) { continue; }
					const FVector3f P0 = Positions[MD->GetVertexInstanceVertex(TVIs[0])];
					const FVector3f P1 = Positions[MD->GetVertexInstanceVertex(TVIs[1])];
					const FVector3f P2 = Positions[MD->GetVertexInstanceVertex(TVIs[2])];
					const FVector3f TC = (P0 + P1 + P2) / 3.0f;
					if (TC.Z < 155.0f || TC.Z > 165.0f || FMath::Abs(TC.X) > 7.0f || FMath::Abs(TC.Y) < 6.0f)
					{
						continue;
					}
					for (const FVector3f& TargetC : TargetCentroids)
					{
						if (FVector3f::DistSquared(TC, TargetC) <= MatchDistSq
							|| FVector3f::DistSquared(FVector3f(TC.X, -TC.Y, TC.Z), TargetC) <= MatchDistSq)
						{
							++MatchedTris;
							bDeletePoly = true;
							break;
						}
					}
					if (bDeletePoly) { break; }
				}
				if (bDeletePoly)
				{
					PolysToDelete.Add(PID);
				}
			}
			UE_LOG(LogTemp, Display, TEXT("[StripEyelashes] Loaded %d target tri centroids -> matched %d tris across %d polygons in LOD0 MeshDescription"),
				TargetCentroids.Num(), MatchedTris, PolysToDelete.Num());
		}

		FString DumpFaceObj;
		FParse::Value(*Params, TEXT("-DumpFaceObj="), DumpFaceObj);

		if (PolysToDelete.Num() == 0)
		{
			if (!DumpFaceObj.IsEmpty())
			{
				DumpFaceRegionObj(MD, DumpFaceObj);
				UE_LOG(LogTemp, Display, TEXT("=== DUMP FACE OBJ PASS ==="));
				return 0;
			}
			UE_LOG(LogTemp, Warning, TEXT("[StripEyelashes] No eyelash plate polygons matched (already stripped?)."));
			return 0;
		}

		SKM->ModifyMeshDescription(0, true);
		MD->DeletePolygons(PolysToDelete);
		FElementIDRemappings Remappings;
		MD->Compact(Remappings);

		USkeletalMesh::FCommitMeshDescriptionParams CommitParams;
		CommitParams.bMarkPackageDirty = true;
		if (!SKM->CommitMeshDescription(0, CommitParams))
		{
			UE_LOG(LogTemp, Error, TEXT("[StripEyelashes] FAIL: CommitMeshDescription(0) returned false"));
			return 22;
		}
		SKM->PostEditChange();

		UPackage* Pkg = SKM->GetOutermost();
		Pkg->MarkPackageDirty();
		const FString FileName = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		if (!UPackage::SavePackage(Pkg, SKM, *FileName, SaveArgs))
		{
			UE_LOG(LogTemp, Error, TEXT("[StripEyelashes] FAIL: SavePackage failed for %s"), *FileName);
			return 23;
		}

		// Optional verification OBJ dump of head/face region directly from the committed LOD0 MeshDescription
		if (!DumpFaceObj.IsEmpty())
		{
			DumpFaceRegionObj(SKM->GetMeshDescription(0), DumpFaceObj);
		}

		UE_LOG(LogTemp, Display, TEXT("[StripEyelashes] PreVerts=%d PrePolys=%d PreTris=%d -> DeletedPolys=%d | PostVerts=%d PostPolys=%d PostTris=%d | Skel=%s PA=%s ClothAssets=%d Mats=%d"),
			PreVerts, PrePolys, PreTris, PolysToDelete.Num(),
			MD->Vertices().Num(), MD->Polygons().Num(), MD->Triangles().Num(),
			*PreSkel, *PrePA, SKM->GetMeshClothingAssets().Num(), SKM->GetMaterials().Num());
		if (SKM->GetMeshClothingAssets().Num() != PreCloth)
		{
			UE_LOG(LogTemp, Error, TEXT("[StripEyelashes] FAIL: ClothingAssets count changed (%d -> %d)!"), PreCloth, SKM->GetMeshClothingAssets().Num());
			return 24;
		}
		UE_LOG(LogTemp, Display, TEXT("=== STRIP EYELASH PLATES SKM PASS ==="));
		return 0;
	}

	// Optional helper mode: clean FBX reimport preserving existing material slots
	FString ReimportFBX, TargetAsset;
	if (FParse::Value(*Params, TEXT("-ReimportFBX="), ReimportFBX) && FParse::Value(*Params, TEXT("-TargetAsset="), TargetAsset))
	{
		UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *TargetAsset);
		if (!SM)
		{
			UE_LOG(LogTemp, Error, TEXT("[IsrionMeshPaintInspect] Reimport FAIL: Cannot load %s"), *TargetAsset);
			return 10;
		}
		const FBoxSphereBounds PreBounds = SM->GetBounds();
		TArray<TObjectPtr<UMaterialInterface>> SavedMats;
		TArray<FName> SavedSlotNames;
		for (const FStaticMaterial& M : SM->GetStaticMaterials())
		{
			SavedMats.Add(M.MaterialInterface);
			SavedSlotNames.Add(M.MaterialSlotName);
		}
		UE_LOG(LogTemp, Display, TEXT("[IsrionMeshPaintInspect] Pre-reimport: Mats=%d BoundsExtent=(%.2f,%.2f,%.2f)"),
			SavedMats.Num(), PreBounds.BoxExtent.X, PreBounds.BoxExtent.Y, PreBounds.BoxExtent.Z);

		if (SM->GetAssetImportData())
		{
			SM->GetAssetImportData()->Update(ReimportFBX);
		}
		const bool bOk = FReimportManager::Instance()->Reimport(SM, false, false, ReimportFBX, nullptr, INDEX_NONE, false, true);
		if (!bOk)
		{
			UE_LOG(LogTemp, Error, TEXT("[IsrionMeshPaintInspect] Reimport FAIL: FReimportManager returned false"));
			return 11;
		}

		// Restore exact material slot assignments if reimport shifted them
		TArray<FStaticMaterial>& NewMats = SM->GetStaticMaterials();
		for (int32 i = 0; i < SavedMats.Num() && i < NewMats.Num(); ++i)
		{
			if (SavedMats[i])
			{
				NewMats[i].MaterialInterface = SavedMats[i];
				NewMats[i].MaterialSlotName = SavedSlotNames[i];
			}
		}
		SM->PostEditChange();
		const FBoxSphereBounds PostBounds = SM->GetBounds();
		UE_LOG(LogTemp, Display, TEXT("[IsrionMeshPaintInspect] Post-reimport: Mats=%d BoundsExtent=(%.2f,%.2f,%.2f)"),
			NewMats.Num(), PostBounds.BoxExtent.X, PostBounds.BoxExtent.Y, PostBounds.BoxExtent.Z);

		UPackage* Pkg = SM->GetOutermost();
		Pkg->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(SM);
		const FString FileName = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		if (!UPackage::SavePackage(Pkg, SM, *FileName, SaveArgs))
		{
			UE_LOG(LogTemp, Error, TEXT("[IsrionMeshPaintInspect] Reimport FAIL: SavePackage failed"));
			return 12;
		}
		UE_LOG(LogTemp, Display, TEXT("=== ISRION REIMPORT PASS ==="));
		return 0;
	}

	FString SMPath, SKMPath, HairPath, DumpDir;
	if (!FParse::Value(*Params, TEXT("-StaticMesh="), SMPath))
	{
		SMPath = TEXT("/Game/World/_GENERATED/Tripo_Temp/Lucia/StaticMeshes/Split/Lucia_Body_WithLegs.Lucia_Body_WithLegs");
	}
	if (!FParse::Value(*Params, TEXT("-SkeletalMesh="), SKMPath))
	{
		SKMPath = TEXT("/Game/World/_GENERATED/Tripo_Temp/Lucia/StaticMeshes/Split/SKM_Lucia_Body_WithLegs_Rigged_F78E_B155.SKM_Lucia_Body_WithLegs_Rigged_F78E_B155");
	}
	if (!FParse::Value(*Params, TEXT("-HairMesh="), HairPath))
	{
		HairPath = TEXT("/Game/World/_GENERATED/Tripo_Temp/Lucia/StaticMeshes/Split/Lucia_Hair.Lucia_Hair");
	}
	FParse::Value(*Params, TEXT("-DumpPreviewDir="), DumpDir);

	bool bAllPass = true;

	// 1. StaticMesh Cache + UV Islands + Texture Discovery + Brush + FloodFill + Undo/Redo
	UStaticMesh* BodySM = LoadObject<UStaticMesh>(nullptr, *SMPath);
	if (!BodySM)
	{
		UE_LOG(LogTemp, Error, TEXT("[IsrionMeshPaintInspect] FAIL: Could not load StaticMesh %s"), *SMPath);
		return 1;
	}

	FIsrionPaintMeshCache SMCache;
	if (!SMCache.BuildFromStaticMesh(BodySM) || SMCache.GetTriangles().Num() < 100)
	{
		UE_LOG(LogTemp, Error, TEXT("[IsrionMeshPaintInspect] FAIL: StaticMesh cache build failed"));
		return 2;
	}

	TArray<FIsrionMaterialSlotTextures> SMSlots;
	FIsrionTextureCanvas::DiscoverMaterialSlots(BodySM, SMSlots);
	UE_LOG(LogTemp, Display, TEXT("[IsrionMeshPaintInspect] StaticMesh Tris=%d Slots=%d BaseColor=%s RM=%s Normal=%s"),
		SMCache.GetTriangles().Num(), SMSlots.Num(),
		(SMSlots.Num() > 0 && SMSlots[0].BaseColorTex.IsValid()) ? *SMSlots[0].BaseColorTex->GetName() : TEXT("None"),
		(SMSlots.Num() > 0 && SMSlots[0].RMTex.IsValid()) ? *SMSlots[0].RMTex->GetName() : TEXT("None"),
		(SMSlots.Num() > 0 && SMSlots[0].NormalTex.IsValid()) ? *SMSlots[0].NormalTex->GetName() : TEXT("None"));

	FIsrionTextureCanvas Canvas;
	FString LoadMsg;
	if (SMSlots.Num() == 0 || !Canvas.LoadSlot(BodySM, SMSlots[0], LoadMsg))
	{
		UE_LOG(LogTemp, Error, TEXT("[IsrionMeshPaintInspect] FAIL: Canvas.LoadSlot failed: %s"), *LoadMsg);
		return 3;
	}

	UE_LOG(LogTemp, Display, TEXT("[IsrionMeshPaintInspect] LivePreviewTex BC=%d(%dx%d fmt=%d) RM=%d Normal=%d"),
		Canvas.GetLiveBaseColorTex() ? 1 : 0,
		Canvas.GetLiveBaseColorTex() ? Canvas.GetLiveBaseColorTex()->GetSizeX() : 0,
		Canvas.GetLiveBaseColorTex() ? Canvas.GetLiveBaseColorTex()->GetSizeY() : 0,
		Canvas.GetLiveBaseColorTex() ? static_cast<int32>(Canvas.GetLiveBaseColorTex()->GetPixelFormat()) : 0,
		Canvas.GetLiveRMTex() ? 1 : 0,
		Canvas.GetLiveNormalTex() ? 1 : 0);

	if (!Canvas.GetLiveBaseColorTex() || Canvas.GetLiveBaseColorTex()->GetPixelFormat() != PF_B8G8R8A8)
	{
		UE_LOG(LogTemp, Error, TEXT("[IsrionMeshPaintInspect] FAIL: LiveBaseColorTex missing or not PF_B8G8R8A8"));
		bAllPass = false;
	}

	const TArray<FColor> OrigBC = Canvas.GetBaseColorBuffer();
	const TArray<FColor> OrigRM = Canvas.GetRMBuffer();

	// Pick a real triangle on slot 0 for raycast & brush test
	int32 SampleTriIdx = 0;
	for (int32 i = 0; i < SMCache.GetTriangles().Num(); ++i)
	{
		if (SMCache.GetTriangles()[i].MaterialIndex == 0)
		{
			SampleTriIdx = i;
			if (i > 500) { break; }
		}
	}
	const FIsrionPaintTri& SampleTri = SMCache.GetTriangles()[SampleTriIdx];
	const FVector HitPos = FVector((SampleTri.Pos[0] + SampleTri.Pos[1] + SampleTri.Pos[2]) / 3.0f);
	const FVector HitNorm = FVector(SampleTri.FaceNormal);
	const FVector2D HitUV = FVector2D((SampleTri.UV[0] + SampleTri.UV[1] + SampleTri.UV[2]) / 3.0f);

	FIsrionMeshPaintBrushSettings Brush;
	Brush.ActiveTool = EIsrionPaintTool::Brush;
	Brush.BrushRadiusCm = 4.0f;
	Brush.BrushStrength = 1.0f;
	Brush.PaintColor = FLinearColor(0.1f, 0.8f, 0.2f, 1.0f);
	Brush.bPaintBaseColor = true;
	Brush.bPaintRoughness = true;
	Brush.TargetRoughness = 0.25f;
	Brush.bPaintMetallic = true;
	Brush.TargetMetallic = 0.90f;

	const bool bPainted = Canvas.ApplyBrushStroke3D(SMCache, HitPos, HitNorm, FVector::ZeroVector, Brush, false, FVector::ZeroVector, false);
	const bool bChangedAfterPaint = (Canvas.GetBaseColorBuffer() != OrigBC) && (Canvas.GetRMBuffer() != OrigRM);

	// Eyedropper readback at painted UV
	FLinearColor SampledCol;
	float SampledR = 0.0f, SampledM = 0.0f, SampledA = 0.0f;
	Canvas.SampleSurfaceAtHit(SMCache, HitUV, SampledCol, SampledR, SampledM, SampledA);

	// Undo must restore byte-exact original buffers
	const bool bUndoOk = Canvas.Undo();
	const bool bRestoredExact = (Canvas.GetBaseColorBuffer() == OrigBC) && (Canvas.GetRMBuffer() == OrigRM);
	const bool bRedoOk = Canvas.Redo();
	const bool bRedoneChanged = (Canvas.GetBaseColorBuffer() != OrigBC);
	Canvas.Undo();

	// Test soft falloff (0.95) to ensure SmoothStep bounds are never inverted
	Brush.ActiveTool = EIsrionPaintTool::Brush;
	Brush.BrushFalloff = 0.95f;
	const bool bSoftPainted = Canvas.ApplyBrushStroke3D(SMCache, HitPos, HitNorm, FVector::ZeroVector, Brush, false, FVector::ZeroVector, false);
	const bool bSoftChanged = (Canvas.GetBaseColorBuffer() != OrigBC);
	Canvas.Undo();
	Brush.BrushFalloff = 0.45f;

	// Test HealInpaint + Normal Map flattening + SmudgeBlur + CloneStamp + FillUVIsland + FillColorWand + FillMaterialSlot + HairStrandBrush
	const TArray<FColor> OrigNorm = Canvas.GetNormalBuffer();
	Brush.ActiveTool = EIsrionPaintTool::HealInpaint;
	const bool bHealed = Canvas.ApplyBrushStroke3D(SMCache, HitPos, HitNorm, FVector::ZeroVector, Brush, false, FVector::ZeroVector, false);
	const bool bHealFlattenedNorm = (Canvas.GetNormalBuffer() != OrigNorm);
	Canvas.Undo();
	const bool bHealUndoNormExact = (Canvas.GetNormalBuffer() == OrigNorm);

	Brush.ActiveTool = EIsrionPaintTool::Brush;
	Brush.bFlattenNormals = true;
	const bool bBrushFlatNorm = Canvas.ApplyBrushStroke3D(SMCache, HitPos, HitNorm, FVector::ZeroVector, Brush, false, FVector::ZeroVector, false)
		&& (Canvas.GetNormalBuffer() != OrigNorm);
	Canvas.Undo();
	Brush.bFlattenNormals = false;

	Brush.ActiveTool = EIsrionPaintTool::SmudgeBlur;
	const bool bSmudged = Canvas.ApplyBrushStroke3D(SMCache, HitPos, HitNorm, FVector::ZeroVector, Brush, false, FVector::ZeroVector, false);
	Canvas.Undo();

	Brush.ActiveTool = EIsrionPaintTool::CloneStamp;
	const bool bCloned = Canvas.ApplyBrushStroke3D(SMCache, HitPos, HitNorm, FVector::ZeroVector, Brush, true, FVector(2.0f, 0.0f, 2.0f), false);
	Canvas.Undo();

	Brush.ActiveTool = EIsrionPaintTool::FillUVIsland;
	const bool bFilledIsland = Canvas.FillUVIsland(SMCache, SampleTriIdx, Brush);
	Canvas.Undo();

	Brush.ActiveTool = EIsrionPaintTool::FillColorWand;
	const bool bFilledWand = Canvas.FillColorWand(SMCache, HitUV, SampleTriIdx, Brush);
	Canvas.Undo();

	const bool bFilledSlot = Canvas.FillMaterialSlot(SMCache, Brush);
	Canvas.Undo();

	Brush.ActiveTool = EIsrionPaintTool::HairStrandBrush;
	const bool bHairStrand = Canvas.ApplyBrushStroke3D(SMCache, HitPos, HitNorm, FVector::ZeroVector, Brush, false, FVector::ZeroVector, false);
	Canvas.Undo();

	const bool bRMParamOk = (SMSlots.Num() > 0 && SMSlots[0].RMParamName != NAME_None);

	UE_LOG(LogTemp, Display, TEXT("[IsrionMeshPaintInspect] SM Paint=%d Soft=%d(%d) RMParam=%s(%d) Changed=%d Sampled=(G=%.2f,R=%.2f,M=%.2f) Undo=%d Exact=%d Redo=%d(%d) Heal=%d(NormFlat=%d,NormUndo=%d) BrushFlatNorm=%d Smudge=%d Clone=%d FillUV=%d Wand=%d Slot=%d Strand=%d"),
		bPainted ? 1 : 0, bSoftPainted ? 1 : 0, bSoftChanged ? 1 : 0,
		SMSlots.Num() > 0 ? *SMSlots[0].RMParamName.ToString() : TEXT("None"), bRMParamOk ? 1 : 0,
		bChangedAfterPaint ? 1 : 0, SampledCol.G, SampledR, SampledM,
		bUndoOk ? 1 : 0, bRestoredExact ? 1 : 0, bRedoOk ? 1 : 0, bRedoneChanged ? 1 : 0,
		bHealed ? 1 : 0, bHealFlattenedNorm ? 1 : 0, bHealUndoNormExact ? 1 : 0, bBrushFlatNorm ? 1 : 0,
		bSmudged ? 1 : 0, bCloned ? 1 : 0,
		bFilledIsland ? 1 : 0, bFilledWand ? 1 : 0, bFilledSlot ? 1 : 0, bHairStrand ? 1 : 0);

	if (!bPainted || !bSoftPainted || !bSoftChanged || !bRMParamOk || !bChangedAfterPaint
		|| !bUndoOk || !bRestoredExact || !bRedoOk || !bRedoneChanged
		|| !bHealFlattenedNorm || !bHealUndoNormExact || !bBrushFlatNorm
		|| !bFilledIsland || !bFilledWand || !bFilledSlot || !bSmudged || !bCloned || !bHairStrand)
	{
		bAllPass = false;
	}

	// 2. SkeletalMesh Cache & DressCloth Painting (Slot 3 on SKM_Lucia_Body_WithLegs_Rigged_F78E_B155)
	USkeletalMesh* BodySKM = LoadObject<USkeletalMesh>(nullptr, *SKMPath);
	if (BodySKM)
	{
		FIsrionPaintMeshCache SKMCache;
		const bool bSKMBuilt = SKMCache.BuildFromSkeletalMesh(BodySKM);
		TArray<FIsrionMaterialSlotTextures> SKMSlots;
		FIsrionTextureCanvas::DiscoverMaterialSlots(BodySKM, SKMSlots);

		bool bSKMDressPaintOk = true;
		if (bSKMBuilt && SKMSlots.Num() > 3)
		{
			FIsrionTextureCanvas SKMCanvas;
			FString SKMLoadMsg;
			const bool bLoadedDress = SKMCanvas.LoadSlot(BodySKM, SKMSlots[3], SKMLoadMsg);
			int32 DressTriIdx = INDEX_NONE;
			for (int32 i = 0; i < SKMCache.GetTriangles().Num(); ++i)
			{
				if (SKMCache.GetTriangles()[i].MaterialIndex == 3)
				{
					DressTriIdx = i;
					break;
				}
			}
			if (bLoadedDress && DressTriIdx != INDEX_NONE)
			{
				const FIsrionPaintTri& DT = SKMCache.GetTriangles()[DressTriIdx];
				const FVector DPos = FVector((DT.Pos[0] + DT.Pos[1] + DT.Pos[2]) / 3.0f);
				const FVector DNorm = FVector(DT.FaceNormal);
				const FVector2D DUV = FVector2D((DT.UV[0] + DT.UV[1] + DT.UV[2]) / 3.0f);
				FIsrionMeshPaintBrushSettings DB;
				DB.ActiveTool = EIsrionPaintTool::Brush;
				DB.BrushRadiusCm = 6.0f;
				DB.BrushStrength = 1.0f;
				DB.PaintColor = FLinearColor(0.05f, 0.25f, 0.90f, 1.0f);
				const TArray<FColor> OrigDressBC = SKMCanvas.GetBaseColorBuffer();
				const bool bDressBrush = SKMCanvas.ApplyBrushStroke3D(SKMCache, DPos, DNorm, FVector::ZeroVector, DB, false, FVector::ZeroVector, false);
				const bool bDressChanged = (SKMCanvas.GetBaseColorBuffer() != OrigDressBC);
				const bool bDressUndo = SKMCanvas.Undo() && (SKMCanvas.GetBaseColorBuffer() == OrigDressBC);
				const bool bDressWand = SKMCanvas.FillColorWand(SKMCache, DUV, DressTriIdx, DB);
				SKMCanvas.Undo();
				const bool bDressRMOk = (SKMSlots[3].RMParamName != NAME_None);
				UE_LOG(LogTemp, Display, TEXT("[IsrionMeshPaintInspect] SKM Dress Slot3: Loaded=%d RMParam=%s(%d) Brush=%d Changed=%d UndoExact=%d Wand=%d"),
					bLoadedDress ? 1 : 0, *SKMSlots[3].RMParamName.ToString(), bDressRMOk ? 1 : 0,
					bDressBrush ? 1 : 0, bDressChanged ? 1 : 0, bDressUndo ? 1 : 0, bDressWand ? 1 : 0);
				bSKMDressPaintOk = bDressBrush && bDressChanged && bDressUndo && bDressWand && bDressRMOk;
			}
			else
			{
				bSKMDressPaintOk = false;
			}
		}

		UE_LOG(LogTemp, Display, TEXT("[IsrionMeshPaintInspect] SkeletalMesh Built=%d Tris=%d Slots=%d DressPaintOk=%d"),
			bSKMBuilt ? 1 : 0, SKMCache.GetTriangles().Num(), SKMSlots.Num(), bSKMDressPaintOk ? 1 : 0);
		if (!bSKMBuilt || SKMCache.GetTriangles().Num() < 100 || !bSKMDressPaintOk)
		{
			bAllPass = false;
		}
	}

	// 3. Hair Studio Realism Test on Lucia_Hair
	UStaticMesh* HairSM = LoadObject<UStaticMesh>(nullptr, *HairPath);
	if (HairSM)
	{
		FIsrionPaintMeshCache HairCache;
		FIsrionTextureCanvas HairCanvas;
		TArray<FIsrionMaterialSlotTextures> HairSlots;
		FIsrionTextureCanvas::DiscoverMaterialSlots(HairSM, HairSlots);
		FString HairMsg;
		if (HairCache.BuildFromStaticMesh(HairSM) && HairSlots.Num() > 0 && HairCanvas.LoadSlot(HairSM, HairSlots[0], HairMsg))
		{
			if (!DumpDir.IsEmpty())
			{
				HairCanvas.SaveDebugPreviewPNG(FPaths::Combine(DumpDir, TEXT("hair_before_bc.png")), 0);
				HairCanvas.SaveDebugPreviewPNG(FPaths::Combine(DumpDir, TEXT("hair_before_rm.png")), 1);
			}

			// Measure pre-hair roughness avg
			double PreRoughSum = 0.0;
			for (const FColor& C : HairCanvas.GetRMBuffer()) { PreRoughSum += C.G / 255.0; }
			const double PreRoughAvg = PreRoughSum / FMath::Max(1, HairCanvas.GetRMBuffer().Num());

			FIsrionHairStudioSettings HairSet;
			HairSet.ApplyPreset(EIsrionHairPreset::EspressoBrown);
			HairSet.bUseWorldGravityFlow = true;
			HairSet.StrandFrequency = 220.0f;
			HairSet.StrandContrast = 0.45f;
			HairSet.HairBaseRoughness = 0.34f;
			HairSet.NormalStrandStrength = 0.68f;

			FString ApplyMsg;
			const bool bHairOk = HairCanvas.ApplyHairStudioEffect(HairCache, HairSet, ApplyMsg);

			double PostRoughSum = 0.0;
			int32 ChangedNorm = 0;
			const TArray<FColor>& PostRM = HairCanvas.GetRMBuffer();
			const TArray<FColor>& PostNorm = HairCanvas.GetNormalBuffer();
			for (int32 i = 0; i < PostRM.Num(); ++i)
			{
				PostRoughSum += PostRM[i].G / 255.0;
				if (PostNorm[i].R != 128 || PostNorm[i].G != 128) { ++ChangedNorm; }
			}
			const double PostRoughAvg = PostRoughSum / FMath::Max(1, PostRM.Num());

			if (!DumpDir.IsEmpty())
			{
				HairCanvas.SaveDebugPreviewPNG(FPaths::Combine(DumpDir, TEXT("hair_after_bc.png")), 0);
				HairCanvas.SaveDebugPreviewPNG(FPaths::Combine(DumpDir, TEXT("hair_after_rm.png")), 1);
				HairCanvas.SaveDebugPreviewPNG(FPaths::Combine(DumpDir, TEXT("hair_after_norm.png")), 2);
			}

			UE_LOG(LogTemp, Display, TEXT("[IsrionMeshPaintInspect] HairStudio Ok=%d Msg='%s' PreRough=%.3f PostRough=%.3f ChangedNormPx=%d"),
				bHairOk ? 1 : 0, *ApplyMsg, PreRoughAvg, PostRoughAvg, ChangedNorm);
			if (!bHairOk || ChangedNorm == 0)
			{
				bAllPass = false;
			}
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("[IsrionMeshPaintInspect] FAIL: Hair load failed"));
			bAllPass = false;
		}
	}

	if (bAllPass)
	{
		UE_LOG(LogTemp, Display, TEXT("=== ISRION MESH PAINT INSPECT: ALL CHECKS PASS ==="));
		return 0;
	}
	UE_LOG(LogTemp, Error, TEXT("=== ISRION MESH PAINT INSPECT: FAILED ==="));
	return 5;
}
