#include "LOCommon.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace LO
{
	static TMap<uint32, UMaterialInstanceDynamic*> GMatCache;

	UMaterialInterface* Mat(const FLinearColor& Color)
	{
		const FColor Key8 = Color.ToFColor(false);
		const uint32 Key = Key8.DWColor();
		if (UMaterialInstanceDynamic** Found = GMatCache.Find(Key))
		{
			if (IsValid(*Found)) return *Found;
		}
		static UMaterialInterface* Base = nullptr;
		if (!IsValid(Base))
		{
			Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		if (!Base) return nullptr;
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, GetTransientPackage());
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
		Mid->AddToRoot();   // kept for the whole session, shared by every actor
		GMatCache.Add(Key, Mid);
		return Mid;
	}

	UMaterialInterface* Surface(const FLinearColor& Color, const TCHAR* Texture, float RepeatMetres, float Detail, float Patches, float Roughness)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/LegonOps/Surfaces/M_LOSurface.M_LOSurface"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/LegonOps/Surfaces/T_LO%s.T_LO%s"), Texture, Texture), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Base || !Tex) return Mat(Color);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, GetTransientPackage());   // the mesh that uses it keeps it
		M->SetVectorParameterValue(TEXT("Color"), Color);
		M->SetTextureParameterValue(TEXT("Detail"), Tex);
		M->SetScalarParameterValue(TEXT("Tiling"), 1.f / FMath::Max(0.05f, RepeatMetres));
		M->SetScalarParameterValue(TEXT("DetailAmount"), Detail);
		M->SetScalarParameterValue(TEXT("PatchAmount"), Patches);
		M->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		return M;
	}

	UTexture2D* Picture(const TCHAR* Name)
	{
		return LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/LegonOps/UI/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	UMaterialInterface* GlowBase()
	{
		static UMaterialInterface* M = nullptr;
		if (!IsValid(M)) M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/LegonOps/FX/M_LOGlow.M_LOGlow"));
		return M;
	}

	UMaterialInterface* SmokeBase()
	{
		static UMaterialInterface* M = nullptr;
		if (!IsValid(M)) M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/LegonOps/FX/M_LOSmoke.M_LOSmoke"));
		return M;
	}

	UObject* FxAsset(const TCHAR* Name)
	{
		return StaticLoadObject(UObject::StaticClass(), nullptr, *FString::Printf(TEXT("/Game/LegonOps/FX/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	static UStaticMesh* LoadMesh(const TCHAR* Path, UStaticMesh*& Slot)
	{
		if (!IsValid(Slot)) Slot = LoadObject<UStaticMesh>(nullptr, Path);
		return Slot;
	}

	UStaticMesh* Cube() { static UStaticMesh* M = nullptr; return LoadMesh(TEXT("/Engine/BasicShapes/Cube.Cube"), M); }
	UStaticMesh* Sphere() { static UStaticMesh* M = nullptr; return LoadMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"), M); }
	UStaticMesh* Cylinder() { static UStaticMesh* M = nullptr; return LoadMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), M); }

	UStaticMeshComponent* AddShape(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& CenterCm,
		const FVector& SizeCm, const FLinearColor& Color, const FRotator& Rot, bool bShadow)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(bShadow);
		C->SetMaterial(0, Mat(Color));
		C->SetupAttachment(Parent);
		C->SetRelativeLocation(CenterCm);
		C->SetRelativeRotation(Rot);
		C->SetRelativeScale3D(SizeCm / 100.f);
		C->RegisterComponent();
		Owner->AddInstanceComponent(C);
		return C;
	}

	bool LoadText(const FString& RelativePath, FString& Out)
	{
		const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("LegonOps"), RelativePath);
		return FFileHelper::LoadFileToString(Out, *Path);
	}
}

void FLOMesh::Commit(UProceduralMeshComponent* Pmc, int32 Section, UMaterialInterface* Material, bool bCollision)
{
	if (!Pmc || T.Num() == 0) return;
	const TArray<FProcMeshTangent> NoTangents;
	Pmc->CreateMeshSection_LinearColor(Section, V, T, N, UV, Shade, NoTangents, bCollision);
	Pmc->SetMaterial(Section, Material);
}
