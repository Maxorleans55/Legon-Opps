// Legon Ops - an enemy soldier. A small state machine:
//   Advance  move toward the player's last known position, steering around walls
//   Alert    spotted the player: turn and wait a reaction delay before the first shot
//   Attack   burst fire with pauses and reloads; the first shots of an engagement miss on purpose
//   Search   lost sight: go to the last known position, then advance again
// Shots are resolved by a hit chance that falls with distance, player movement and crouching. Only a few
// soldiers may fire at once (attack tokens), so the player is never shot by everyone together.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LOMotion.h"
#include "LOSoldier.generated.h"

class ALOPlayer;
class ALOCampus;
class UBoxComponent;
class USkeletalMeshComponent;
class UAnimSequence;

UCLASS()
class LEGONOPS_API ALOSoldier : public AActor
{
	GENERATED_BODY()

public:
	ALOSoldier();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	void Setup(ALOPlayer* InPlayer, ALOCampus* InCampus, float InAccuracy);
	/** Returns true when this hit kills the soldier */
	bool ApplyDamage(float Damage, const FVector& From);
	bool IsAlive() const { return Health > 0.f; }
	float HealthFraction() const { return FMath::Clamp(Health / 100.f, 0.f, 1.f); }

	float LastShot = -99.f;
	static int32 TokensFree;

private:
	enum class EState : uint8 { Advance, Alert, Attack, Search };
	EState State = EState::Advance;

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<USceneComponent> Body;
	UPROPERTY() TObjectPtr<USceneComponent> LegL;
	UPROPERTY() TObjectPtr<USceneComponent> LegR;
	UPROPERTY() TObjectPtr<USceneComponent> Muzzle;
	UPROPERTY() TArray<TObjectPtr<UBoxComponent>> Hitboxes;
	/** The Blender soldier (Content/LegonOps/Soldier), when it has been imported; otherwise the box soldier is used */
	UPROPERTY() TObjectPtr<USkeletalMeshComponent> Skel;
	UPROPERTY() TArray<TObjectPtr<UAnimSequence>> Clips;   // keeps them from being unloaded
	enum class EAnim : uint8 { Idle, Walk, Run, Shoot, Death, None };
	EAnim Playing = EAnim::None;
	void PlayAnim(EAnim A);
	bool BuildSkeletal();

	TWeakObjectPtr<ALOPlayer> Player;
	TWeakObjectPtr<ALOCampus> Campus;
	/** Turns the imported model to face +X (Blender's front is -Y) */
	static constexpr float ModelYaw = -90.f;
	float Health = 100.f, Speed = 360.f, Accuracy = 1.f, Damage = 9.f;
	FVector LastKnown = FVector::ZeroVector, Steer = FVector::ZeroVector;
	float StateTime = 0.f, SteerTime = 0.f, Cooldown = 0.f, NextShot = 0.f, DeadTime = 0.f, WalkPhase = 0.f, ReactDelay = 0.5f;
	int32 BurstLeft = 0, Magazine = 30, EngagementShots = 0;
	FLOSpring TipS, RollS;   // the body knocked by a hit, and leaning into its walk
	bool bHasToken = false, bBuilt = false;

	void Build();
	USceneComponent* Limb(const FVector& Hip, const FVector& Size, const FLinearColor& Cloth, const FLinearColor& Boot);
	void Hitbox(const FVector& Center, const FVector& Size, FName Tag);
	void ReleaseToken() { if (bHasToken) { bHasToken = false; TokensFree++; } }
	FVector Eye() const { return GetActorLocation() + FVector(0, 0, 170.f); }
	bool CanSee() const;
	void Shoot(float Dt, float Dist);
	void Face(const FVector& P, float Rate);
	float MoveToward(const FVector& Goal, float Dt, float Pace);
	bool Blocked(const FVector& Dir) const;
	void Animate(float SpeedNow, float Dt);
};
