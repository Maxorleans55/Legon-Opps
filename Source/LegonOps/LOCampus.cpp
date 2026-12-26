#include "LOCampus.h"
#include "LOCommon.h"
#include "ProceduralMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Algo/Reverse.h"

namespace
{
	constexpr float Floor = 3.4f;   // metres per storey
	constexpr float Bay = 3.6f;     // metres per window bay

	const FLinearColor RoofColors[3] = {
		FLinearColor(0.74f, 0.33f, 0.2f), FLinearColor(0.68f, 0.29f, 0.19f), FLinearColor(0.79f, 0.4f, 0.24f) };

	// sRGB-looking values from the Unity version, turned into the linear colours Unreal materials expect
	FLinearColor C(float R, float G, float B) { return FLinearColor::FromSRGBColor(FColor(uint8(R * 255), uint8(G * 255), uint8(B * 255))); }

	TArray<FVector2D> ReadRing(const TArray<TSharedPtr<FJsonValue>>& P)
	{
		TArray<FVector2D> R;
		for (int32 i = 0; i + 1 < P.Num(); i += 2)
			R.Add(FVector2D(P[i]->AsNumber(), -P[i + 1]->AsNumber()));   // the converter's z points south
		return R;
	}

	bool IsLandmarkName(const FString& Name)
	{
		const FString S = Name.ToLower();
		return S.Contains(TEXT("balme")) || S.Contains(TEXT("great hall")) || S.Contains(TEXT("commonwealth")) ||
			S.Contains(TEXT("akuafo")) || S.Contains(TEXT("legon hall")) || S.Contains(TEXT("volta hall")) ||
			S.Contains(TEXT("sarbah")) || S.Contains(TEXT("nelson")) || S.Contains(TEXT("sey hall"));
	}

	// OpenStreetMap has no height for the big landmarks, so they use their real storeys
	float LandmarkHeight(const FString& Name, float MapHeight)
	{
		const FString S = Name.ToLower();
		if (S.Contains(TEXT("balme library"))) return 13.6f;
		if (S.Contains(TEXT("great hall"))) return 17.f;
		return MapHeight;
	}

	FLinearColor AreaColor(const FString& Kind)
	{
		if (Kind == TEXT("pitch")) return C(0.27f, 0.6f, 0.26f);
		if (Kind == TEXT("track")) return C(0.68f, 0.31f, 0.24f);
		if (Kind == TEXT("stadium")) return C(0.6f, 0.58f, 0.55f);
		if (Kind == TEXT("market")) return C(0.74f, 0.63f, 0.47f);
		return C(0.3f, 0.52f, 0.27f);
	}
}

// ------------------------------------------------------------------------------------------------ geometry
namespace LOGeom
{
	float SignedArea(const TArray<FVector2D>& R)
	{
		float A = 0.f;
		for (int32 i = 0, j = R.Num() - 1; i < R.Num(); j = i++) A += R[j].X * R[i].Y - R[i].X * R[j].Y;
		return A * 0.5f;
	}

	// Drops repeated points, the closing point and nearly straight corners
	TArray<FVector2D> Clean(const TArray<FVector2D>& Src)
	{
		TArray<FVector2D> Pts;
		for (const FVector2D& P : Src)
			if (Pts.Num() == 0 || FVector2D::DistSquared(P, Pts.Last()) > 0.09f) Pts.Add(P);
		if (Pts.Num() > 2 && FVector2D::DistSquared(Pts[0], Pts.Last()) < 0.09f) Pts.Pop();
		bool bChanged = true;
		while (bChanged && Pts.Num() > 3)
		{
			bChanged = false;
			for (int32 i = 0; i < Pts.Num(); i++)
			{
				const FVector2D A = Pts[(i + Pts.Num() - 1) % Pts.Num()], B = Pts[i], Cc = Pts[(i + 1) % Pts.Num()];
				const FVector2D AB = (B - A).GetSafeNormal(), BC = (Cc - B).GetSafeNormal();
				if (FMath::Abs(AB.X * BC.Y - AB.Y * BC.X) < 0.04f && FVector2D::DotProduct(AB, BC) > 0.f) { Pts.RemoveAt(i); bChanged = true; break; }
			}
		}
		return Pts;
	}

	// Moves every edge inward by D (outward when D is negative), mitred and clamped. The ring must be counter-clockwise.
	TArray<FVector2D> Offset(const TArray<FVector2D>& Ring, float D)
	{
		const int32 N = Ring.Num();
		TArray<FVector2D> Res;
		Res.Reserve(N);
		const float Limit = FMath::Abs(D) * 2.5f;
		for (int32 i = 0; i < N; i++)
		{
			const FVector2D Prev = Ring[(i + N - 1) % N], P = Ring[i], Next = Ring[(i + 1) % N];
			const FVector2D E1 = (P - Prev).GetSafeNormal(), E2 = (Next - P).GetSafeNormal();
			const FVector2D N1(-E1.Y, E1.X), N2(-E2.Y, E2.X);
			FVector2D M = N1 + N2;
			if (M.SizeSquared() < 1e-6f) M = N1; else M.Normalize();
			const float K = FVector2D::DotProduct(M, N1);
			const float Len = FMath::Min(Limit, FMath::Abs(D) / FMath::Max(0.2f, K));
			Res.Add(P + M * Len * FMath::Sign(D));
		}
		return Res;
	}

	bool Inside(const TArray<FVector2D>& R, float X, float Z)
	{
		bool bIn = false;
		for (int32 i = 0, j = R.Num() - 1; i < R.Num(); j = i++)
			if ((R[i].Y > Z) != (R[j].Y > Z) && X < (R[j].X - R[i].X) * (Z - R[i].Y) / (R[j].Y - R[i].Y) + R[i].X) bIn = !bIn;
		return bIn;
	}

	static bool PointInTri(const FVector2D& P, const FVector2D& A, const FVector2D& B, const FVector2D& Cc)
	{
		auto Cross = [](const FVector2D& O, const FVector2D& U, const FVector2D& V) { return (U.X - O.X) * (V.Y - O.Y) - (U.Y - O.Y) * (V.X - O.X); };
		const float D1 = Cross(A, B, P), D2 = Cross(B, Cc, P), D3 = Cross(Cc, A, P);
		const bool bNeg = D1 < 0 || D2 < 0 || D3 < 0, bPos = D1 > 0 || D2 > 0 || D3 > 0;
		return !(bNeg && bPos);
	}

	TArray<int32> Triangulate(const TArray<FVector2D>& Ring)
	{
		TArray<int32> Out;
		const int32 N = Ring.Num();
		if (N < 3) return Out;
		TArray<int32> Idx;
		for (int32 i = 0; i < N; i++) Idx.Add(i);
		if (SignedArea(Ring) < 0.f) Algo::Reverse(Idx);
		int32 Guard = 0;
		while (Idx.Num() > 3 && Guard++ < N * N)
		{
			bool bCut = false;
			for (int32 i = 0; i < Idx.Num(); i++)
			{
				const int32 Ia = Idx[(i + Idx.Num() - 1) % Idx.Num()], Ib = Idx[i], Ic = Idx[(i + 1) % Idx.Num()];
				const FVector2D A = Ring[Ia], B = Ring[Ib], Cc = Ring[Ic];
				if ((B.X - A.X) * (Cc.Y - A.Y) - (B.Y - A.Y) * (Cc.X - A.X) <= 1e-6f) continue;   // reflex corner
				bool bEar = true;
				for (int32 k : Idx)
				{
					if (k == Ia || k == Ib || k == Ic) continue;
					if (PointInTri(Ring[k], A, B, Cc)) { bEar = false; break; }
				}
				if (!bEar) continue;
				Out.Add(Ia); Out.Add(Ib); Out.Add(Ic);
				Idx.RemoveAt(i);
				bCut = true;
				break;
			}
			if (!bCut) break;   // broken outline: give up on the rest
		}
		if (Idx.Num() == 3) { Out.Add(Idx[0]); Out.Add(Idx[1]); Out.Add(Idx[2]); }
		return Out;
	}
}

// ------------------------------------------------------------------------------------------------ actor
ALOCampus::ALOCampus()
{
	PrimaryActorTick.bCanEverTick = true;
	Solid = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Solid"));
	SetRootComponent(Solid);
	Solid->bUseAsyncCooking = false;
	Solid->SetCollisionProfileName(TEXT("BlockAll"));
	Detail = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Detail"));
	Detail->SetupAttachment(Solid);
	Detail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

bool ALOCampus::Load(FString& OutError)
{
	FString Text;
	if (!LO::LoadText(TEXT("legon-campus.json"), Text)) { OutError = TEXT("Content/LegonOps/legon-campus.json is missing."); return false; }
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) { OutError = TEXT("legon-campus.json could not be read."); return false; }

	const TSharedPtr<FJsonObject>* Terrain;
	if (Root->TryGetObjectField(TEXT("terrain"), Terrain))
	{
		TX0 = (*Terrain)->GetNumberField(TEXT("x0"));
		TZ0 = (*Terrain)->GetNumberField(TEXT("z0"));
		TStep = (*Terrain)->GetNumberField(TEXT("step"));
		TNX = (*Terrain)->GetIntegerField(TEXT("nx"));
		TNZ = (*Terrain)->GetIntegerField(TEXT("nz"));
		for (const TSharedPtr<FJsonValue>& V : (*Terrain)->GetArrayField(TEXT("h"))) TH.Add(V->AsNumber());
	}
	for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("buildings")))
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		FBuildingSrc B;
		O->TryGetStringField(TEXT("n"), B.Name);
		B.H = O->GetNumberField(TEXT("h"));
		B.Ring = ReadRing(O->GetArrayField(TEXT("p")));
		if (B.Ring.Num() >= 3) SrcBuildings.Add(MoveTemp(B));
	}
	for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("roads")))
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		FRoadSrc R;
		R.W = O->GetNumberField(TEXT("w"));
		R.Pts = ReadRing(O->GetArrayField(TEXT("p")));
		if (R.Pts.Num() >= 2) SrcRoads.Add(MoveTemp(R));
	}
	const TArray<TSharedPtr<FJsonValue>>* Areas;
	if (Root->TryGetArrayField(TEXT("areas"), Areas))
		for (const TSharedPtr<FJsonValue>& V : *Areas)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			FAreaSrc A;
			A.Kind = O->GetStringField(TEXT("k"));
			A.Ring = ReadRing(O->GetArrayField(TEXT("p")));
			if (A.Ring.Num() >= 3) SrcAreas.Add(MoveTemp(A));
		}
	const TArray<TSharedPtr<FJsonValue>>* Trees;
	if (Root->TryGetArrayField(TEXT("trees"), Trees)) SrcTrees = ReadRing(*Trees);
	const TArray<TSharedPtr<FJsonValue>>* Lms;
	if (Root->TryGetArrayField(TEXT("landmarks"), Lms))
		for (const TSharedPtr<FJsonValue>& V : *Lms)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			FLandmarkSrc L;
			L.Key = O->GetStringField(TEXT("key"));
			L.Label = O->GetStringField(TEXT("label"));
			L.X = O->GetNumberField(TEXT("x"));
			L.Z = -O->GetNumberField(TEXT("z"));
			L.bApprox = false;
			O->TryGetBoolField(TEXT("approx"), L.bApprox);
			SrcLandmarks.Add(L);
		}
	if (SrcBuildings.Num() == 0) { OutError = TEXT("legon-campus.json has no buildings."); return false; }
	return true;
}

float ALOCampus::HeightAt(float X, float Z) const
{
	if (TNX < 2 || TNZ < 2 || TH.Num() < TNX * TNZ) return 0.f;
	const float Fx = FMath::Clamp((X - TX0) / TStep, 0.f, TNX - 1.001f);
	const float Fz = FMath::Clamp((-Z - TZ0) / TStep, 0.f, TNZ - 1.001f);
	const int32 I = int32(Fx), J = int32(Fz);
	const float Ax = Fx - I, Az = Fz - J;
	const float A = TH[J * TNX + I], B = TH[J * TNX + I + 1], Cc = TH[(J + 1) * TNX + I], D = TH[(J + 1) * TNX + I + 1];
	return FMath::Lerp(FMath::Lerp(A, B, Ax), FMath::Lerp(Cc, D, Ax), Az);
}

bool ALOCampus::InsideBuilding(float X, float Z) const
{
	const TArray<int32>* List = RingGrid.Find(Key(FMath::FloorToInt(X / Cell), FMath::FloorToInt(Z / Cell)));
	if (!List) return false;
	for (int32 K : *List) if (LOGeom::Inside(Rings[K], X, Z)) return true;
	return false;
}

// ------------------------------------------------------------------------------------------------ walking map
bool ALOCampus::Walkable(const FIntPoint& Sq)
{
	const int64 K = Key(Sq.X, Sq.Y);
	if (const bool* Seen = WalkSeen.Find(K)) return *Seen;
	const float X = (Sq.X + 0.5f) * FlowStep, Z = (Sq.Y + 0.5f) * FlowStep, R = 0.9f;   // R: room for the shoulders
	const bool bFree = !InsideBuilding(X, Z) && !InsideBuilding(X + R, Z) && !InsideBuilding(X - R, Z) && !InsideBuilding(X, Z + R) && !InsideBuilding(X, Z - R);
	WalkSeen.Add(K, bFree);
	return bFree;
}

uint16 ALOCampus::FlowOf(const FIntPoint& Sq) const
{
	const int32 X = Sq.X - FlowAt.X + FlowR, Y = Sq.Y - FlowAt.Y + FlowR;
	return Flow.Num() > 0 && X >= 0 && Y >= 0 && X < FlowN && Y < FlowN ? Flow[Y * FlowN + X] : FlowNone;
}

void ALOCampus::FlowTo(const FVector& Goal)
{
	const FIntPoint At = FlowCell(Goal);
	if (At == FlowAt && Flow.Num() > 0) return;
	FlowAt = At;
	Flow.Init(FlowNone, FlowN * FlowN);
	typedef TPair<uint16, int32> FNode;
	auto Less = [](const FNode& A, const FNode& B) { return A.Key < B.Key; };
	TArray<FNode> Open;
	// the goal may be standing against a wall: start from every free square around it
	for (int32 y = -1; y <= 1; y++)
		for (int32 x = -1; x <= 1; x++)
			if (Walkable(FIntPoint(At.X + x, At.Y + y)) || (x == 0 && y == 0))
			{
				const int32 I = (y + FlowR) * FlowN + x + FlowR;
				Flow[I] = uint16(10 * (FMath::Abs(x) + FMath::Abs(y)));
				Open.HeapPush(FNode(Flow[I], I), Less);
			}
	while (Open.Num() > 0)
	{
		FNode N;
		Open.HeapPop(N, Less);
		if (N.Key > Flow[N.Value]) continue;
		const int32 X = N.Value % FlowN, Y = N.Value / FlowN;
		for (int32 y = -1; y <= 1; y++)
			for (int32 x = -1; x <= 1; x++)
			{
				const int32 Nx = X + x, Ny = Y + y;
				if ((x == 0 && y == 0) || Nx < 0 || Ny < 0 || Nx >= FlowN || Ny >= FlowN) continue;
				const uint16 Cost = N.Key + (x != 0 && y != 0 ? 14 : 10);
				const int32 I = Ny * FlowN + Nx;
				if (Cost >= Flow[I]) continue;
				const FIntPoint W(Nx - FlowR + At.X, Ny - FlowR + At.Y);
				if (!Walkable(W)) continue;
				if (x != 0 && y != 0 && (!Walkable(FIntPoint(W.X - x, W.Y)) || !Walkable(FIntPoint(W.X, W.Y - y)))) continue;   // no cutting corners
				Flow[I] = Cost;
				Open.HeapPush(FNode(Cost, I), Less);
			}
	}
}

bool ALOCampus::CanWalkFrom(const FVector& From) const
{
	const FIntPoint Sq = FlowCell(From);
	if (Flow.Num() == 0 || FMath::Abs(Sq.X - FlowAt.X) > FlowR || FMath::Abs(Sq.Y - FlowAt.Y) > FlowR) return true;
	return FlowOf(Sq) != FlowNone;
}

bool ALOCampus::FlowDir(const FVector& From, FVector& OutDir) const
{
	FIntPoint Sq = FlowCell(From);
	if (Flow.Num() == 0 || FMath::Abs(Sq.X - FlowAt.X) > FlowR || FMath::Abs(Sq.Y - FlowAt.Y) > FlowR) return false;
	auto Next = [this](const FIntPoint& A)
	{
		FIntPoint Best = A;
		uint16 Low = FlowOf(A);
		for (int32 y = -1; y <= 1; y++)
			for (int32 x = -1; x <= 1; x++)
			{
				const FIntPoint B(A.X + x, A.Y + y);
				const uint16 V = FlowOf(B);
				if (V >= Low) continue;
				if (x != 0 && y != 0 && FlowOf(A) != FlowNone && (FlowOf(FIntPoint(A.X + x, A.Y)) == FlowNone || FlowOf(FIntPoint(A.X, A.Y + y)) == FlowNone)) continue;
				Low = V; Best = B;
			}
		return Best;
	};
	// look a few squares ahead and head straight for the furthest one with nothing in between, so the walk is not a zigzag
	const FVector2D Me(From.Y / 100.0, From.X / 100.0);
	FVector2D Aim = Me;
	bool bAny = false;
	for (int32 i = 0; i < 7; i++)
	{
		const FIntPoint N = Next(Sq);
		if (N == Sq) break;
		Sq = N;
		const FVector2D To((Sq.X + 0.5) * FlowStep, (Sq.Y + 0.5) * FlowStep);
		bool bClear = true;
		const int32 Parts = FMath::CeilToInt32(FVector2D::Distance(Me, To) / 0.8);
		for (int32 k = 1; k < Parts && bClear && bAny; k++)
		{
			const FVector2D Q = FMath::Lerp(Me, To, double(k) / Parts);
			bClear = FlowOf(FIntPoint(FMath::FloorToInt32(Q.X / FlowStep), FMath::FloorToInt32(Q.Y / FlowStep))) != FlowNone;
		}
		if (!bClear) break;
		Aim = To;
		bAny = true;
	}
	if (!bAny) return false;
	OutDir = FVector(Aim.Y - Me.Y, Aim.X - Me.X, 0.0).GetSafeNormal();
	return !OutDir.IsNearlyZero();
}

const FLOLandmark* ALOCampus::FindLandmark(const FString& K) const
{
	for (const FLOLandmark& L : Landmarks) if (L.Key == K) return &L;
	return nullptr;
}

FVector ALOCampus::G(const FVector2D& P, float LiftM) const
{
	return LO::U2E(P.X, HeightAt(P.X, P.Y) + LiftM, P.Y);
}

void ALOCampus::Build()
{
	FLOMesh Ground, Walls, LandmarkWalls, Glass, Louvres;
	TArray<FLOMesh> Roofs;
	Roofs.SetNum(3);
	BuildTerrain(Ground);
	BuildBuildings(Walls, LandmarkWalls, Roofs, Glass, Louvres);

	int32 S = 0;
	Ground.Commit(Solid, S++, LO::Surface(C(0.33f, 0.42f, 0.22f), TEXT("Grass"), 3.f, 1.f, 0.6f, 0.95f), true);
	// Each solid part has a component of its own. Adding them as sections of one mesh left only the first section (the
	// ground) in the collision: bullets, sight lines and the camera all went straight through the buildings.
	auto Block = [this](FLOMesh& M, UMaterialInterface* Mat)
	{
		if (M.IsEmpty()) return;
		UProceduralMeshComponent* P = NewObject<UProceduralMeshComponent>(this);
		P->bUseAsyncCooking = false;
		P->SetupAttachment(Solid);
		P->SetCollisionProfileName(TEXT("BlockAll"));
		P->RegisterComponent();
		M.Commit(P, 0, Mat, true);
	};
	Block(Walls, LO::Surface(C(0.90f, 0.88f, 0.83f), TEXT("Plaster"), 5.f, 1.f, 0.25f, 0.85f));
	Block(LandmarkWalls, LO::Surface(C(0.95f, 0.92f, 0.84f), TEXT("Plaster"), 5.f, 1.f, 0.25f, 0.85f));
	for (int32 r = 0; r < Roofs.Num(); r++) Block(Roofs[r], LO::Surface(C(RoofColors[r].R, RoofColors[r].G, RoofColors[r].B), TEXT("RoofTile"), 1.2f, 1.f, 0.6f, 0.8f));

	int32 D = 0;
	Glass.Commit(Detail, D++, LO::Surface(C(0.20f, 0.27f, 0.33f), TEXT("Plaster"), 5.f, 0.f, 0.5f, 0.12f), false);
	Louvres.Commit(Detail, D++, LO::Mat(C(0.42f, 0.47f, 0.5f)), false);
	BuildAreas();
	BuildRoads();
	BuildTrees();
	BuildLabels();
}

void ALOCampus::BuildTerrain(FLOMesh& Ground)
{
	if (TNX < 2 || TNZ < 2) return;
	auto TV = [this](int32 I, int32 J)
	{
		I = FMath::Min(I, TNX - 1); J = FMath::Min(J, TNZ - 1);
		const float H = TH.Num() == TNX * TNZ ? TH[J * TNX + I] : 0.f;
		return LO::U2E(TX0 + I * TStep, H, -(TZ0 + J * TStep));
	};
	const int32 Stride = FMath::Max(1, FMath::CeilToInt(FMath::Max(TNX, TNZ) / 220.f));
	for (int32 J = 0; J + Stride < TNZ; J += Stride)
		for (int32 I = 0; I + Stride < TNX; I += Stride)
		{
			const FVector A = TV(I, J), B = TV(I + Stride, J), Cc = TV(I + Stride, J + Stride), Dd = TV(I, J + Stride);
			Ground.TriUp(A, B, Cc);
			Ground.TriUp(A, Cc, Dd);
		}
}

// Sports fields, the oval track, parks and the market, just above the ground, from their OpenStreetMap outlines
void ALOCampus::BuildAreas()
{
	const TCHAR* Order[] = { TEXT("park"), TEXT("market"), TEXT("stadium"), TEXT("track"), TEXT("pitch") };
	int32 Section = Detail->GetNumSections();
	for (int32 o = 0; o < 5; o++)
	{
		FLOMesh M;
		const float Lift = 0.05f + o * 0.03f;
		for (const FAreaSrc& A : SrcAreas)
		{
			if (A.Kind != Order[o]) continue;
			TArray<FVector2D> Ring = A.Ring;
			if (Ring.Num() > 3 && FVector2D::DistSquared(Ring[0], Ring.Last()) < 0.01f) Ring.Pop();
			const TArray<int32> Tris = LOGeom::Triangulate(Ring);
			for (int32 k = 0; k + 2 < Tris.Num(); k += 3)
				M.TriUp(G(Ring[Tris[k]], Lift), G(Ring[Tris[k + 1]], Lift), G(Ring[Tris[k + 2]], Lift));
		}
		M.Commit(Detail, Section++, LO::Surface(AreaColor(Order[o]), o == 0 || o == 4 ? TEXT("Grass") : TEXT("Asphalt"), 3.f, o == 0 || o == 4 ? 0.9f : 0.5f, 0.6f, 0.95f), false);
	}
}

void ALOCampus::BuildBuildings(FLOMesh& Walls, FLOMesh& LandmarkWalls, TArray<FLOMesh>& Roofs, FLOMesh& Glass, FLOMesh& Louvres)
{
	int32 Index = 0;
	for (const FBuildingSrc& B : SrcBuildings)
	{
		float Lo = TNumericLimits<float>::Max(), Hi = TNumericLimits<float>::Lowest();
		for (const FVector2D& P : B.Ring)
		{
			const float H = HeightAt(P.X, P.Y);
			Lo = FMath::Min(Lo, H); Hi = FMath::Max(Hi, H);
		}
		const bool bLandmark = !B.Name.IsEmpty() && IsLandmarkName(B.Name);
		const float Height = FMath::Max(3.f, LandmarkHeight(B.Name, B.H));
		Building(bLandmark ? LandmarkWalls : Walls, Roofs[Index++ % Roofs.Num()], Glass, Louvres, B.Ring, Hi, Lo, Height);

		const int32 Idx = Rings.Add(B.Ring);
		FBox2D Box(B.Ring);
		RingCenters.Add(Box.GetCenter());
		RingRadii.Add(Box.GetExtent().Size());
		for (int32 GX = FMath::FloorToInt(Box.Min.X / Cell); GX <= FMath::FloorToInt(Box.Max.X / Cell); GX++)
			for (int32 GZ = FMath::FloorToInt(Box.Min.Y / Cell); GZ <= FMath::FloorToInt(Box.Max.Y / Cell); GZ++)
				RingGrid.FindOrAdd(Key(GX, GZ)).Add(Idx);
	}
	BuildingCount = Rings.Num();
}

/**
 * The Legon look: white walls with rows of louvred windows (one per 3.6 m bay on every storey), at the
 * storey count from the map height, and an orange-red clay hipped roof with overhanging eaves.
 */
void ALOCampus::Building(FLOMesh& Walls, FLOMesh& Roof, FLOMesh& Glass, FLOMesh& Louvres, const TArray<FVector2D>& Outline,
	float Ground, float Lowest, float Height)
{
	const TArray<FVector2D> Ring = LOGeom::Clean(Outline);
	if (Ring.Num() < 3) return;
	const int32 Floors = FMath::Max(1, FMath::RoundToInt(Height / Floor));
	const float Y0 = Lowest - 0.4f;
	const float Y1 = Ground + Floors * Floor + 0.6f;
	const float Area = LOGeom::SignedArea(Ring);
	const int32 N = Ring.Num();
	for (int32 i = 0; i < N; i++)
	{
		const FVector2D P = Ring[i], Q = Ring[(i + 1) % N];
		const FVector2D E = Q - P;
		const float Len = E.Size();
		if (Len < 0.05f) continue;
		const FVector2D Out2 = (Area > 0.f ? FVector2D(E.Y, -E.X) : FVector2D(-E.Y, E.X)) / Len;
		const FVector Out = LO::U2EDir(FVector(Out2.X, 0.f, Out2.Y));
		// two strips: the foot of the wall is darker where it meets the ground, and the top under the eaves
		const float Ym = FMath::Min(Ground + 1.5f, Y1 - 0.5f);
		Walls.Quad(LO::U2E(P.X, Y0, P.Y), LO::U2E(P.X, Ym, P.Y), LO::U2E(Q.X, Ym, Q.Y), LO::U2E(Q.X, Y0, Q.Y), Out, 0.55f, 1.f, 1.f, 0.55f);
		Walls.Quad(LO::U2E(P.X, Ym, P.Y), LO::U2E(P.X, Y1, P.Y), LO::U2E(Q.X, Y1, Q.Y), LO::U2E(Q.X, Ym, Q.Y), Out, 1.f, 0.82f, 0.82f, 1.f);

		// windows: glass with two lighter louvre slats, slightly in front of the wall
		const int32 Bays = FMath::RoundToInt(Len / Bay);
		if (Bays < 1) continue;
		for (int32 F = 0; F < Floors; F++)
		{
			const float Fy = Ground + F * Floor;
			for (int32 Bb = 0; Bb < Bays; Bb++)
			{
				const float T0 = (Bb + 0.22f) / Bays, T1 = (Bb + 0.78f) / Bays;
				const FVector2D A = P + E * T0 + Out2 * 0.04f, Bq = P + E * T1 + Out2 * 0.04f;
				const float V0 = Fy + 0.28f * Floor, V1 = Fy + 0.8f * Floor;
				Glass.Quad(LO::U2E(A.X, V0, A.Y), LO::U2E(A.X, V1, A.Y), LO::U2E(Bq.X, V1, Bq.Y), LO::U2E(Bq.X, V0, Bq.Y), Out, 1.f, 0.35f, 0.35f, 1.f);   // darker under the lintel
				const FVector2D A2 = A + Out2 * 0.03f, B2 = Bq + Out2 * 0.03f;
				for (float Sv : { 0.42f, 0.6f })
				{
					const float S0 = Fy + Sv * Floor, S1 = S0 + 0.06f * Floor;
					Louvres.Quad(LO::U2E(A2.X, S0, A2.Y), LO::U2E(A2.X, S1, A2.Y), LO::U2E(B2.X, S1, B2.Y), LO::U2E(B2.X, S0, B2.Y), Out);
				}
			}
		}
	}
	HippedRoof(Roof, Ring, Y1);
}

// Hipped roof: slopes from an overhanging eave up to an inset ridge outline, closed on top
void ALOCampus::HippedRoof(FLOMesh& Roof, TArray<FVector2D> Ring, float Y1)
{
	if (LOGeom::SignedArea(Ring) < 0.f) Algo::Reverse(Ring);
	const float Area = LOGeom::SignedArea(Ring);
	const int32 N = Ring.Num();
	float Per = 0.f;
	for (int32 i = 0; i < N; i++) Per += FVector2D::Distance(Ring[(i + 1) % N], Ring[i]);
	const float Width = 2.f * Area / FMath::Max(1.f, Per);
	const float D = FMath::Clamp(Width * 0.55f, 0.8f, 6.f);
	const float Rise = D * 0.58f;
	const TArray<FVector2D> Eave = LOGeom::Offset(Ring, -0.6f);
	const TArray<FVector2D> Ridge = LOGeom::Offset(Ring, D);
	const float YTop = Y1 + Rise;
	for (int32 i = 0; i < N; i++)
	{
		const int32 j = (i + 1) % N;
		const FVector A = LO::U2E(Eave[i].X, Y1, Eave[i].Y), B = LO::U2E(Eave[j].X, Y1, Eave[j].Y);
		const FVector Cc = LO::U2E(Ridge[j].X, YTop, Ridge[j].Y), E = LO::U2E(Ridge[i].X, YTop, Ridge[i].Y);
		const FVector Along = (B - A).GetSafeNormal();   // tile rows run along the eave
		Roof.TriUp(A, B, Cc, Along);
		Roof.TriUp(A, Cc, E, Along);
	}
	const TArray<int32> Tris = LOGeom::Triangulate(Ridge);
	for (int32 k = 0; k + 2 < Tris.Num(); k += 3)
		Roof.TriUp(LO::U2E(Ridge[Tris[k]].X, YTop, Ridge[Tris[k]].Y), LO::U2E(Ridge[Tris[k + 1]].X, YTop, Ridge[Tris[k + 1]].Y),
			LO::U2E(Ridge[Tris[k + 2]].X, YTop, Ridge[Tris[k + 2]].Y));
}

void ALOCampus::BuildRoads()
{
	FLOMesh Major, Foot;
	for (const FRoadSrc& R : SrcRoads)
	{
		FLOMesh& Set = R.W >= 4.f ? Major : Foot;
		const float Hw = R.W / 2.f, Lift = R.W >= 4.f ? 0.12f : 0.1f;
		for (int32 i = 0; i + 1 < R.Pts.Num(); i++)
		{
			const FVector2D P = R.Pts[i], Q = R.Pts[i + 1];
			const float Len = FVector2D::Distance(P, Q);
			if (Len < 0.01f) continue;
			const int32 Steps = FMath::Max(1, FMath::CeilToInt(Len / 6.f));
			const FVector2D Nrm = FVector2D(-(Q.Y - P.Y), Q.X - P.X) / Len * Hw;
			for (int32 s = 0; s < Steps; s++)
			{
				const FVector2D U = FMath::Lerp(P, Q, float(s) / Steps), V = FMath::Lerp(P, Q, float(s + 1) / Steps);
				const FVector A = G(U + Nrm, Lift), B = G(V + Nrm, Lift), Cc = G(V - Nrm, Lift), D = G(U - Nrm, Lift);
				Set.TriUp(A, B, Cc);
				Set.TriUp(A, Cc, D);
			}
		}
	}
	int32 S = Detail->GetNumSections();
	Major.Commit(Detail, S++, LO::Surface(C(0.30f, 0.30f, 0.31f), TEXT("Asphalt"), 2.5f, 1.f, 0.5f, 0.9f), false);
	Foot.Commit(Detail, S++, LO::Surface(C(0.62f, 0.55f, 0.45f), TEXT("Asphalt"), 2.f, 0.8f, 0.5f, 0.95f), false);
}

// Only the trees mapped in OpenStreetMap: a trunk and a low-poly crown each
void ALOCampus::BuildTrees()
{
	FLOMesh Trunks, Crowns;
	FRandomStream Rnd(5650);
	for (const FVector2D& S : SrcTrees)
	{
		if (InsideBuilding(S.X, S.Y)) continue;
		const float H = 6.f + Rnd.FRand() * 5.f;
		const FVector Base = G(S, 0.f);
		const float R = 25.f, TrunkH = H * 45.f;
		for (int32 i = 0; i < 5; i++)
		{
			const float A0 = i * 2 * PI / 5, A1 = (i + 1) * 2 * PI / 5;
			const FVector P0 = Base + FVector(FMath::Cos(A0), FMath::Sin(A0), 0) * R, P1 = Base + FVector(FMath::Cos(A1), FMath::Sin(A1), 0) * R;
			const FVector Out(FMath::Cos((A0 + A1) / 2), FMath::Sin((A0 + A1) / 2), 0);
			Trunks.Quad(P0, P0 + FVector(0, 0, TrunkH), P1 + FVector(0, 0, TrunkH), P1, Out);
		}
		// a broad crown made of lumpy leaf clusters, dark underneath
		const FVector Cn = Base + FVector(0, 0, H * 66.f);
		for (int32 b = 0; b < 9; b++)
		{
			const float Ba = b * 2.4f + Rnd.FRand(), Bd = b == 0 ? 0.f : H * (13.f + 9.f * Rnd.FRand());
			const FVector Bc = Cn + FVector(FMath::Cos(Ba) * Bd, FMath::Sin(Ba) * Bd, H * (b == 0 ? 9.f : -5.f + 12.f * Rnd.FRand()));
			const float Br = H * (15.f + 6.f * Rnd.FRand());
			constexpr int32 Sides = 9, Rows = 6;
			FVector Pt[Rows + 1][Sides];
			for (int32 j = 0; j <= Rows; j++)
				for (int32 i = 0; i < Sides; i++)
				{
					const float La = PI * j / Rows - PI / 2, Lo = (i + 0.5f * (j % 2)) * 2 * PI / Sides;
					const float Rr = Br * (j == 0 || j == Rows ? 1.f : 0.86f + 0.28f * Rnd.FRand());
					Pt[j][i] = Bc + FVector(FMath::Cos(La) * FMath::Cos(Lo), FMath::Cos(La) * FMath::Sin(Lo), FMath::Sin(La) * 0.78f) * Rr;
				}
			auto Leaf = [&](const FVector& P0, const FVector& P1, const FVector& P2)
			{
				auto Sh = [&](const FVector& P) { return FMath::Clamp(0.62f + 0.45f * float((P.Z - Cn.Z) / (H * 24.f)), 0.3f, 1.05f); };
				const FVector Mid = (P0 + P1 + P2) / 3.f - Bc;
				if (FVector::CrossProduct(P1 - P0, P2 - P0).SizeSquared() > 1.f) Crowns.Tri(P0, P1, P2, Mid, Sh(P0), Sh(P1), Sh(P2));
			};
			for (int32 j = 0; j < Rows; j++)
				for (int32 i = 0; i < Sides; i++)
				{
					const int32 k = (i + 1) % Sides;
					Leaf(Pt[j][i], Pt[j + 1][i], Pt[j + 1][k]);
					Leaf(Pt[j][i], Pt[j + 1][k], Pt[j][k]);
				}
		}
	}
	int32 Sct = Detail->GetNumSections();
	Trunks.Commit(Detail, Sct++, LO::Surface(C(0.36f, 0.27f, 0.20f), TEXT("Plaster"), 1.f, 1.f, 0.5f, 0.95f), false);
	Crowns.Commit(Detail, Sct++, LO::Surface(C(0.25f, 0.40f, 0.16f), TEXT("Grass"), 1.5f, 1.3f, 0.8f, 0.9f), false);
}

void ALOCampus::BuildLabels()
{
	for (const FLandmarkSrc& L : SrcLandmarks)
	{
		FLOLandmark Lm;
		Lm.Key = L.Key; Lm.Label = L.Label; Lm.bApprox = L.bApprox;
		Lm.Pos = LO::U2E(L.X, HeightAt(L.X, L.Z), L.Z);
		Landmarks.Add(Lm);

		UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
		T->SetupAttachment(Solid);
		T->SetWorldLocation(Lm.Pos + FVector(0, 0, 4400.f));
		T->SetText(FText::FromString(L.bApprox ? L.Label + TEXT("\n(approximate location)") : L.Label));
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetWorldSize(700.f);
		T->SetTextRenderColor(FColor(23, 59, 138));
		T->RegisterComponent();
		Labels.Add(T);
	}
}

void ALOCampus::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!Cam) return;
	const FVector Eye = Cam->GetCameraLocation();
	for (UTextRenderComponent* T : Labels)
	{
		if (!T) continue;
		FVector D = Eye - T->GetComponentLocation();
		D.Z = 0.f;
		T->SetVisibility(bShowLabels && D.Size() > 15000.f);   // only far landmarks, as signposts
		if (!D.IsNearlyZero()) T->SetWorldRotation(D.Rotation());   // text reads from its +X side
	}
}
