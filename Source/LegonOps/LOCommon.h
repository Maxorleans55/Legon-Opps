// Legon Ops - shared helpers: Unity-to-Unreal coordinates, colour materials, basic shapes and a mesh builder.
//
// The campus data and the old Unity game use metres with x = east, y = up, z = north.
// Unreal uses centimetres with X = forward (north), Y = right (east), Z = up. Both are left-handed,
// so the mapping (x, y, z) -> (z, x, y) keeps the handedness.
#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UTexture2D;
class UStaticMesh;
class UStaticMeshComponent;
class USceneComponent;
class UProceduralMeshComponent;

namespace LO
{
	/** Unity-style metres (x east, y up, z north) to an Unreal position in centimetres */
	inline FVector U2E(float UX, float UY, float UZ) { return FVector(UZ * 100.f, UX * 100.f, UY * 100.f); }
	/** Same mapping for a direction (no scaling) */
	inline FVector U2EDir(const FVector& U) { return FVector(U.Z, U.X, U.Y); }

	/** A lit colour material (BasicShapeMaterial with its Color parameter), cached per colour */
	UMaterialInterface* Mat(const FLinearColor& Color);

	/**
	 * A lit surface with a tiling detail texture and large soft patches (M_LOSurface, made by Tools/Unreal/import_look.py).
	 * Texture is one of Grass, Plaster, RoofTile, Asphalt. Falls back to the plain colour if it is not there yet.
	 */
	UMaterialInterface* Surface(const FLinearColor& Color, const TCHAR* Texture, float RepeatMetres, float Detail = 1.f, float Patches = 0.5f, float Roughness = 0.9f);
	/** Interface pictures in /Game/LegonOps/UI (T_LOIconRifle, T_LOVignette...); null if not imported yet */
	UTexture2D* Picture(const TCHAR* Name);

	/** The effect materials made by Tools/Unreal/make_fx_materials.py (null if not made yet) */
	UMaterialInterface* GlowBase();    // additive light: Color, Intensity, Opacity
	UMaterialInterface* SmokeBase();   // soft translucent: Color, Intensity, Opacity

	/** An effect asset in /Game/LegonOps/FX, or null */
	UObject* FxAsset(const TCHAR* Name);

	UStaticMesh* Cube();      // 100 cm cube, centred
	UStaticMesh* Sphere();    // 100 cm diameter
	UStaticMesh* Cylinder();  // 100 cm diameter, 100 cm tall, centred

	/** Adds a coloured shape under Parent. SizeCm is the full size. No collision. */
	UStaticMeshComponent* AddShape(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& CenterCm,
		const FVector& SizeCm, const FLinearColor& Color, const FRotator& Rot = FRotator::ZeroRotator, bool bShadow = true);

	inline UStaticMeshComponent* AddBox(AActor* Owner, USceneComponent* Parent, const FVector& CenterCm, const FVector& SizeCm,
		const FLinearColor& Color, const FRotator& Rot = FRotator::ZeroRotator, bool bShadow = true)
	{
		return AddShape(Owner, Parent, Cube(), CenterCm, SizeCm, Color, Rot, bShadow);
	}

	/** Reads a text file from Content/LegonOps (works in the editor and in packaged builds) */
	bool LoadText(const FString& RelativePath, FString& Out);
}

/**
 * Collects triangles for one procedural mesh section. Every triangle gets the outward normal it is given and is
 * wound so its front faces that way (Unreal draws counter-clockwise triangles as front faces), so callers never
 * have to think about winding order.
 */
struct FLOMesh
{
	TArray<FVector> V;
	TArray<int32> T;
	TArray<FVector> N;
	TArray<FVector2D> UV;           // metres, so textures repeat at a real size
	TArray<FLinearColor> Shade;     // vertex colour: darkens corners and wall feet (cheap ambient shadow)

	/** Along is the texture's sideways direction; left out, it is level with the ground (or east on flat ground) */
	void Tri(FVector A, FVector B, FVector C, const FVector& Normal, float Sa = 1.f, float Sb = 1.f, float Sc = 1.f, const FVector& Along = FVector::ZeroVector)
	{
		// counter-clockwise seen from the front means the plain cross product points away from the viewer
		if (FVector::DotProduct(FVector::CrossProduct(B - A, C - A), Normal) > 0.f) { Swap(B, C); Swap(Sb, Sc); }
		const FVector Nn = Normal.GetSafeNormal();
		FVector U = Along;
		if (U.IsNearlyZero()) U = FMath::Abs(Nn.Z) > 0.6f ? FVector(0, 1, 0) : FVector::CrossProduct(FVector::UpVector, Nn).GetSafeNormal();
		const FVector W = FMath::Abs(Nn.Z) > 0.6f && Along.IsNearlyZero() ? FVector(-1, 0, 0) : FVector::CrossProduct(U, Nn).GetSafeNormal();
		const int32 I = V.Num();
		const FVector P[3] = { A, B, C };
		const float S[3] = { Sa, Sb, Sc };
		for (int32 k = 0; k < 3; k++)
		{
			V.Add(P[k]); N.Add(Nn); T.Add(I + k);
			UV.Add(FVector2D(FVector::DotProduct(P[k], U), FVector::DotProduct(P[k], W)) / 100.0);
			Shade.Add(FLinearColor(S[k], S[k], S[k], 1.f));
		}
	}

	/** Triangle facing up (+Z) */
	void TriUp(const FVector& A, const FVector& B, const FVector& C, const FVector& Along = FVector::ZeroVector)
	{
		FVector Nrm = FVector::CrossProduct(B - A, C - A);
		if (Nrm.Z < 0.f) Nrm = -Nrm;
		Tri(A, B, C, Nrm, 1.f, 1.f, 1.f, Along);
	}

	/** Quad a-b-c-d (in ring order) facing Normal */
	void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Normal,
		float Sa = 1.f, float Sb = 1.f, float Sc = 1.f, float Sd = 1.f)
	{
		Tri(A, B, C, Normal, Sa, Sb, Sc);
		Tri(A, C, D, Normal, Sa, Sc, Sd);
	}

	bool IsEmpty() const { return T.Num() == 0; }
	void Commit(UProceduralMeshComponent* Pmc, int32 Section, UMaterialInterface* Material, bool bCollision);
};
