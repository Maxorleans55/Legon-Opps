#include "LOGunModel.h"
#include "LOCommon.h"
#include "ProceduralMeshComponent.h"

namespace
{
	struct FObjData
	{
		TArray<FVector> Pos;                 // file units: barrel +X, up +Y (right-handed)
		TArray<FString> FaceMat;
		TArray<TArray<int32>> Faces;
		TMap<FString, FLinearColor> Colors;
	};

	int32 ParseIndex(const FString& Token, int32 Count)
	{
		FString First = Token;
		int32 Slash;
		if (Token.FindChar(TEXT('/'), Slash)) First = Token.Left(Slash);
		const int32 I = FCString::Atoi(*First);
		return I < 0 ? Count + I : I - 1;
	}

	bool Read(const FString& Name, FObjData& D)
	{
		FString Obj, Mtl;
		if (!LO::LoadText(FString::Printf(TEXT("Guns/%s_obj.txt"), *Name), Obj)) return false;
		if (LO::LoadText(FString::Printf(TEXT("Guns/%s_mtl.txt"), *Name), Mtl))
		{
			TArray<FString> Lines;
			Mtl.ParseIntoArrayLines(Lines);
			FString Cur;
			for (const FString& L : Lines)
			{
				TArray<FString> P;
				L.TrimStartAndEnd().ParseIntoArrayWS(P);
				if (P.Num() >= 2 && P[0] == TEXT("newmtl")) Cur = P[1];
				else if (P.Num() >= 4 && P[0] == TEXT("Kd"))
					D.Colors.Add(Cur, FLinearColor(FCString::Atof(*P[1]), FCString::Atof(*P[2]), FCString::Atof(*P[3])));
			}
		}
		TArray<FString> Lines;
		Obj.ParseIntoArrayLines(Lines);
		FString Cur = TEXT("default");
		for (const FString& L : Lines)
		{
			TArray<FString> P;
			L.TrimStartAndEnd().ParseIntoArrayWS(P);
			if (P.Num() == 0) continue;
			if (P[0] == TEXT("v") && P.Num() >= 4)
				D.Pos.Add(FVector(FCString::Atof(*P[1]), FCString::Atof(*P[2]), FCString::Atof(*P[3])));
			else if (P[0] == TEXT("usemtl") && P.Num() >= 2) Cur = P[1];
			else if (P[0] == TEXT("f") && P.Num() >= 4)
			{
				TArray<int32> F;
				for (int32 i = 1; i < P.Num(); i++) F.Add(ParseIndex(P[i], D.Pos.Num()));
				D.Faces.Add(F);
				D.FaceMat.Add(Cur);
			}
		}
		return D.Pos.Num() > 0 && D.Faces.Num() > 0;
	}
}

UProceduralMeshComponent* LOGunModel::Spawn(AActor* Owner, USceneComponent* Parent, const FString& Name, float LengthCm,
	FVector& OutMuzzle, float& OutTop)
{
	OutMuzzle = FVector::ZeroVector;
	OutTop = 0.f;
	FObjData D;
	if (!Read(Name, D)) return nullptr;

	FBox Bounds(D.Pos);
	const float S = LengthCm / FMath::Max(0.01f, Bounds.Max.X - Bounds.Min.X);
	// file (x, y up, z) -> Unreal local (X forward, Y right, Z up); swapping y and z also turns the
	// right-handed file into Unreal's left-handed space
	auto Map = [S](const FVector& P) { return FVector(P.X * S, P.Z * S, P.Y * S); };

	TMap<FString, FLOMesh> Sections;
	for (int32 f = 0; f < D.Faces.Num(); f++)
	{
		const TArray<int32>& F = D.Faces[f];
		FLOMesh& M = Sections.FindOrAdd(D.FaceMat[f]);
		for (int32 k = 1; k + 1 < F.Num(); k++)
		{
			if (!D.Pos.IsValidIndex(F[0]) || !D.Pos.IsValidIndex(F[k]) || !D.Pos.IsValidIndex(F[k + 1])) continue;
			const FVector A = D.Pos[F[0]], B = D.Pos[F[k]], C = D.Pos[F[k + 1]];
			const FVector Nf = FVector::CrossProduct(B - A, C - A);   // OBJ faces are counter-clockwise (right-handed)
			if (Nf.IsNearlyZero()) continue;
			M.Tri(Map(A), Map(B), Map(C), FVector(Nf.X, Nf.Z, Nf.Y));
		}
	}

	UProceduralMeshComponent* Pmc = NewObject<UProceduralMeshComponent>(Owner);
	Pmc->SetupAttachment(Parent);
	Pmc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pmc->SetCastShadow(false);
	Pmc->RegisterComponent();
	Owner->AddInstanceComponent(Pmc);
	int32 Index = 0;
	for (TPair<FString, FLOMesh>& Pair : Sections)
	{
		const FLinearColor* Col = D.Colors.Find(Pair.Key);
		Pair.Value.Commit(Pmc, Index++, LO::Mat(Col ? *Col : FLinearColor(0.05f, 0.05f, 0.05f)), false);
	}

	// barrel tip: the average height of the points near the front end
	float Sum = 0.f;
	int32 Count = 0;
	for (const FVector& P : D.Pos) if (P.X > Bounds.Max.X - 0.08f) { Sum += P.Y; Count++; }
	const float BarrelY = Count > 0 ? Sum / Count : Bounds.GetCenter().Y;
	OutMuzzle = FVector(Bounds.Max.X * S, Bounds.GetCenter().Z * S, BarrelY * S);
	OutTop = Bounds.Max.Y * S;
	return Pmc;
}
