// Legon Ops - the real University of Ghana (Legon) campus, built at runtime from OpenStreetMap data in
// Content/LegonOps/legon-campus.json (the same file the Unity version used).
// Map data (c) OpenStreetMap contributors, ODbL. Terrain: AWS Terrain Tiles.
//
// Positions inside this class are "campus metres": x = east, z = north (FVector2D(x, z)); heights in metres.
// LO::U2E turns them into Unreal centimetres.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LOCommon.h"
#include "LOCampus.generated.h"

class UProceduralMeshComponent;
class UTextRenderComponent;

USTRUCT()
struct FLOLandmark
{
	GENERATED_BODY()
	FString Key, Label;
	FVector Pos = FVector::ZeroVector;   // Unreal cm, on the ground
	bool bApprox = false;
};

UCLASS()
class LEGONOPS_API ALOCampus : public AActor
{
	GENERATED_BODY()

public:
	ALOCampus();
	virtual void Tick(float DeltaSeconds) override;

	/** Reads the JSON. Returns false (with a reason) if the file is missing or broken. */
	bool Load(FString& OutError);
	/** Builds the ground, areas, buildings, roads, trees and labels */
	void Build();

	/** Ground height in metres at campus x (east), z (north) */
	float HeightAt(float X, float Z) const;
	/** Ground height in Unreal cm under an Unreal position */
	float GroundZ(const FVector& P) const { return HeightAt(P.Y / 100.f, P.X / 100.f) * 100.f; }
	bool InsideBuilding(float X, float Z) const;
	bool InsideBuildingUE(const FVector& P) const { return InsideBuilding(P.Y / 100.f, P.X / 100.f); }

	/** The walking map: how far every 2 m square within 160 m is from Goal on foot, round the buildings. Only worked
	 *  out again when Goal has moved to another square, so it can be called every frame */
	void FlowTo(const FVector& Goal);
	/** The way to walk from here to get to the goal. False: no map here, or already there */
	bool FlowDir(const FVector& From, FVector& OutDir) const;
	/** False only when it is known that there is no way from here to the goal */
	bool CanWalkFrom(const FVector& From) const;

	TArray<FLOLandmark> Landmarks;
	bool bShowLabels = true;   // off behind the menus
	const FLOLandmark* FindLandmark(const FString& Key) const;

	/** Building outlines in campus metres, for the map and radar */
	TArray<TArray<FVector2D>> Rings;
	TArray<FVector2D> RingCenters;
	TArray<float> RingRadii;
	int32 BuildingCount = 0;

private:
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Solid;   // ground, walls, roofs (with collision)
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Detail;  // areas, roads, windows, trees (no collision)
	UPROPERTY() TArray<TObjectPtr<UTextRenderComponent>> Labels;

	// terrain grid
	float TX0 = 0, TZ0 = 0, TStep = 12;
	int32 TNX = 0, TNZ = 0;
	TArray<float> TH;

	struct FBuildingSrc { FString Name; float H; TArray<FVector2D> Ring; };
	struct FRoadSrc { float W; TArray<FVector2D> Pts; };
	struct FAreaSrc { FString Kind; TArray<FVector2D> Ring; };
	struct FLandmarkSrc { FString Key, Label; float X, Z; bool bApprox; };
	TArray<FBuildingSrc> SrcBuildings;
	TArray<FRoadSrc> SrcRoads;
	TArray<FAreaSrc> SrcAreas;
	TArray<FVector2D> SrcTrees;
	TArray<FLandmarkSrc> SrcLandmarks;

	TMap<int64, TArray<int32>> RingGrid;
	static constexpr float Cell = 40.f;
	static int64 Key(int32 GX, int32 GZ) { return (int64(GX) << 32) ^ int64(uint32(GZ)); }

	static constexpr int32 FlowR = 80;
	static constexpr int32 FlowN = FlowR * 2 + 1;
	static constexpr float FlowStep = 2.f;
	static constexpr uint16 FlowNone = 65535;
	TArray<uint16> Flow;
	FIntPoint FlowAt = FIntPoint(MAX_int32, 0);
	TMap<int64, bool> WalkSeen;   // squares already checked against the buildings
	static FIntPoint FlowCell(const FVector& P) { return FIntPoint(FMath::FloorToInt32(P.Y / 100.0 / FlowStep), FMath::FloorToInt32(P.X / 100.0 / FlowStep)); }
	bool Walkable(const FIntPoint& C);
	uint16 FlowOf(const FIntPoint& C) const;

	FVector G(const FVector2D& P, float LiftM) const;   // campus point on the ground, lifted, in Unreal cm

	void BuildTerrain(FLOMesh& Ground);
	void BuildAreas();
	void BuildBuildings(FLOMesh& Walls, FLOMesh& LandmarkWalls, TArray<FLOMesh>& Roofs, FLOMesh& Glass, FLOMesh& Louvres);
	void BuildRoads();
	void BuildTrees();
	void BuildLabels();
	void Building(FLOMesh& Walls, FLOMesh& Roof, FLOMesh& Glass, FLOMesh& Louvres, const TArray<FVector2D>& Outline,
		float Ground, float Lowest, float Height);
	void HippedRoof(FLOMesh& Roof, TArray<FVector2D> Ring, float Y1);
};

namespace LOGeom
{
	float SignedArea(const TArray<FVector2D>& R);
	TArray<FVector2D> Clean(const TArray<FVector2D>& Src);
	TArray<FVector2D> Offset(const TArray<FVector2D>& Ring, float D);
	/** Ear clipping; returns index triples */
	TArray<int32> Triangulate(const TArray<FVector2D>& Ring);
	bool Inside(const TArray<FVector2D>& R, float X, float Z);
}
