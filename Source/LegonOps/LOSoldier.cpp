#include "LOSoldier.h"
#include "LOCampus.h"
#include "LOCommon.h"
#include "LOFx.h"
#include "LOGameMode.h"
#include "LOGunModel.h"
#include "LOPlayer.h"
#include "LOSound.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"

int32 ALOSoldier::TokensFree = 3;

namespace
{
	// sight and walking only check the campus and walls, not other soldiers
	FCollisionObjectQueryParams WorldOnly() { return FCollisionObjectQueryParams(ECC_WorldStatic); }
	FLinearColor C(float R, float G, float B) { return FLinearColor::FromSRGBColor(FColor(uint8(R * 255), uint8(G * 255), uint8(B * 255))); }

	// The imported Blender soldier: found by type and name under /Game/LegonOps/Soldier, so the exact asset
	// names the importer picks do not matter. Looked up once per session.
	struct FSoldierAssets
	{
		TWeakObjectPtr<USkeletalMesh> Mesh;
		TWeakObjectPtr<UAnimSequence> Anims[5];
		bool bSearched = false;
	};
	FSoldierAssets GSoldier;

	const FSoldierAssets& SoldierAssets()
	{
		bool bStale = false;
		for (const TWeakObjectPtr<UAnimSequence>& A : GSoldier.Anims) bStale |= A.IsStale();
		if (GSoldier.bSearched && GSoldier.Mesh.IsValid() && !bStale) return GSoldier;
		GSoldier = FSoldierAssets();
		GSoldier.bSearched = true;
		IAssetRegistry& Reg = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FAssetData> Found;
		Reg.GetAssetsByPath(FName(TEXT("/Game/LegonOps/Soldier")), Found, true);
		const TCHAR* Names[5] = { TEXT("Idle"), TEXT("Walk"), TEXT("Run"), TEXT("Shoot"), TEXT("Death") };
		for (const FAssetData& A : Found)
		{
			const FString N = A.AssetName.ToString();
			if (A.AssetClassPath == USkeletalMesh::StaticClass()->GetClassPathName()) GSoldier.Mesh = Cast<USkeletalMesh>(A.GetAsset());
			else if (A.AssetClassPath == UAnimSequence::StaticClass()->GetClassPathName())
				for (int32 i = 0; i < 5; i++)
					if (N.EndsWith(Names[i]) || N.Contains(FString(TEXT("_")) + Names[i])) GSoldier.Anims[i] = Cast<UAnimSequence>(A.GetAsset());
		}
		return GSoldier;
	}
}

ALOSoldier::ALOSoldier()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void ALOSoldier::Setup(ALOPlayer* InPlayer, ALOCampus* InCampus, float InAccuracy)
{
	Player = InPlayer;
	Campus = InCampus;
	Accuracy = InAccuracy;
	if (InPlayer) LastKnown = InPlayer->FeetPosition();
	ReactDelay = 0.35f + FMath::FRand() * 0.3f;
	Build();
}

void ALOSoldier::EndPlay(const EEndPlayReason::Type Reason)
{
	ReleaseToken();
	Super::EndPlay(Reason);
}

// ------------------------------------------------------------------------------------------------ model and hitboxes
// The soldier faces +X. Sizes in cm.
void ALOSoldier::Build()
{
	if (bBuilt) return;
	bBuilt = true;
	if (BuildSkeletal()) return;
	const FLinearColor Camo = C(0.32f, 0.34f, 0.24f), CamoDark = C(0.22f, 0.24f, 0.17f), Vest = C(0.18f, 0.19f, 0.15f);
	const FLinearColor Skin = C(0.45f, 0.3f, 0.22f), Boots = C(0.08f, 0.08f, 0.08f), Metal = C(0.1f, 0.1f, 0.11f);

	Body = NewObject<USceneComponent>(this);
	Body->SetupAttachment(Root);
	Body->RegisterComponent();
	LegL = Limb(FVector(0, -13, 90), FVector(20, 18, 90), CamoDark, Boots);
	LegR = Limb(FVector(0, 13, 90), FVector(20, 18, 90), CamoDark, Boots);
	LO::AddBox(this, Body, FVector(0, 0, 125), FVector(28, 50, 65), Camo);
	LO::AddBox(this, Body, FVector(2, 0, 130), FVector(34, 54, 45), Vest);
	LO::AddShape(this, Body, LO::Sphere(), FVector(0, 0, 175), FVector(30), Skin);
	LO::AddShape(this, Body, LO::Sphere(), FVector(0, 0, 182), FVector(38, 36, 24), CamoDark);   // helmet
	LO::AddBox(this, Body, FVector(18, -26, 132), FVector(14, 14, 50), Camo, FRotator(-60, 0, 0));   // left arm forward
	LO::AddBox(this, Body, FVector(16, 26, 132), FVector(14, 14, 50), Camo, FRotator(-70, 0, 0));    // right arm

	USceneComponent* Gun = NewObject<USceneComponent>(this);
	Gun->SetupAttachment(Body);
	Gun->SetRelativeLocation(FVector(10, 10, 135));
	Gun->RegisterComponent();
	Muzzle = NewObject<USceneComponent>(this);
	Muzzle->SetupAttachment(Gun);
	Muzzle->RegisterComponent();
	FVector Mz;
	float Top;
	if (LOGunModel::Spawn(this, Gun, TEXT("AssaultRifle_1"), 85.f, Mz, Top)) Muzzle->SetRelativeLocation(Mz);
	else
	{
		LO::AddBox(this, Gun, FVector(20, 0, 0), FVector(70, 6, 9), Metal);
		LO::AddBox(this, Gun, FVector(15, 0, -10), FVector(6, 4, 14), Metal);
		Muzzle->SetRelativeLocation(FVector(60, 0, 0));
	}

	// hitboxes: head (the weapon's headshot multiplier), torso, legs (0.75x)
	Hitbox(FVector(0, 0, 178), FVector(30, 30, 32), TEXT("LOHead"));
	Hitbox(FVector(0, 0, 125), FVector(36, 56, 70), TEXT("LOBody"));
	Hitbox(FVector(0, 0, 45), FVector(26, 42, 90), TEXT("LOLegs"));
}

bool ALOSoldier::BuildSkeletal()
{
	const FSoldierAssets& A = SoldierAssets();
	if (!A.Mesh.IsValid()) return false;
	for (const TWeakObjectPtr<UAnimSequence>& S : A.Anims) Clips.Add(S.Get());
	Body = NewObject<USceneComponent>(this);
	Body->SetupAttachment(Root);
	Body->RegisterComponent();
	Skel = NewObject<USkeletalMeshComponent>(this);
	Skel->SetupAttachment(Body);
	Skel->SetSkeletalMesh(A.Mesh.Get());
	Skel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Skel->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Skel->bEnableUpdateRateOptimizations = true;   // far soldiers animate less often (cheaper on built-in graphics)
	Skel->SetRelativeRotation(FRotator(0.f, ModelYaw, 0.f));
	Skel->RegisterComponent();
	AddInstanceComponent(Skel);
	Muzzle = NewObject<USceneComponent>(this);
	Muzzle->SetupAttachment(Skel, TEXT("muzzle"));
	Muzzle->RegisterComponent();
	PlayAnim(EAnim::Idle);
	Hitbox(FVector(0, 0, 165), FVector(30, 30, 32), TEXT("LOHead"));
	Hitbox(FVector(0, 0, 120), FVector(40, 50, 66), TEXT("LOBody"));
	Hitbox(FVector(0, 0, 45), FVector(30, 40, 90), TEXT("LOLegs"));
	return true;
}

void ALOSoldier::PlayAnim(EAnim Which)
{
	if (!Skel || Which == Playing) return;
	const FSoldierAssets& A = SoldierAssets();
	UAnimSequence* Seq = A.Anims[int32(Which)].Get();
	if (!Seq && Which == EAnim::Run) Seq = A.Anims[int32(EAnim::Walk)].Get();
	if (!Seq) return;
	Playing = Which;
	Skel->PlayAnimation(Seq, Which != EAnim::Death);
}

USceneComponent* ALOSoldier::Limb(const FVector& Hip, const FVector& Size, const FLinearColor& Cloth, const FLinearColor& Boot)
{
	USceneComponent* T = NewObject<USceneComponent>(this);
	T->SetupAttachment(Body);
	T->SetRelativeLocation(Hip);
	T->RegisterComponent();
	LO::AddBox(this, T, FVector(0, 0, -Size.Z * 0.5f), Size, Cloth);
	LO::AddBox(this, T, FVector(5, 0, -Size.Z + 6.f), FVector(Size.X + 12.f, Size.Y + 2.f, 12.f), Boot);
	return T;
}

void ALOSoldier::Hitbox(const FVector& Center, const FVector& Size, FName Tag)
{
	UBoxComponent* B = NewObject<UBoxComponent>(this);
	B->SetupAttachment(Root);
	B->SetRelativeLocation(Center);
	B->SetBoxExtent(Size * 0.5f);
	B->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	B->SetCollisionObjectType(ECC_WorldDynamic);
	B->SetCollisionResponseToAllChannels(ECR_Ignore);
	B->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);   // the player's shots
	B->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);         // the player cannot walk through
	B->ComponentTags.Add(Tag);
	B->RegisterComponent();
	Hitboxes.Add(B);
}

// ------------------------------------------------------------------------------------------------ damage
bool ALOSoldier::ApplyDamage(float Dmg, const FVector& From)
{
	if (!IsAlive()) return false;
	Health -= Dmg;
	LastKnown = From;
	{
		const FVector D = GetActorRotation().UnrotateVector((GetActorLocation() - From).GetSafeNormal2D());
		const float Big = FMath::Clamp(Dmg / 34.f, 0.6f, 2.f);
		TipS.Knock(-D.X * 7.f * Big, 3.5f);
		RollS.Knock(D.Y * 7.f * Big + FMath::FRandRange(-3.f, 3.f), 3.5f);
	}
	if (State == EState::Advance || State == EState::Search) { State = EState::Alert; StateTime = 0.f; }
	if (Health > 0.f) return false;
	DeadTime = 0.f;
	ReleaseToken();
	for (UBoxComponent* B : Hitboxes) if (B) B->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	return true;
}

// ------------------------------------------------------------------------------------------------ AI
bool ALOSoldier::CanSee() const
{
	const ALOPlayer* P = Player.Get();
	if (!P) return false;
	const FVector Target = P->HeadPosition();
	const FVector D = Target - Eye();
	if (D.Size() > 9500.f) return false;
	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByObjectType(Hit, Eye(), Target - D.GetSafeNormal() * 50.f, WorldOnly());
}

void ALOSoldier::Tick(float Dt)
{
	Super::Tick(Dt);
	if (Dt <= 0.f) return;
	if (!IsAlive())
	{
		DeadTime += Dt;
		if (Skel) PlayAnim(EAnim::Death);
		else
		{
			const float T = FMath::Clamp(DeadTime / 0.45f, 0.f, 1.f);
			Body->SetRelativeRotation(FRotator(-88.f * T * T, 0, 0));   // fall backwards
		}
		if (DeadTime > 6.f) Destroy();
		return;
	}
	ALOPlayer* P = Player.Get();
	if (!P || !P->IsAlive()) { Animate(0.f, Dt); return; }

	StateTime += Dt;
	const bool bSees = CanSee();
	if (bSees) LastKnown = P->FeetPosition();
	const float Dist = FVector::Dist(GetActorLocation(), P->FeetPosition());
	float Move = 0.f;
	switch (State)
	{
	case EState::Advance:
		if (bSees && Dist < 7000.f) { State = EState::Alert; StateTime = 0.f; EngagementShots = 0; break; }
		Move = MoveToward(LastKnown, Dt, 1.f);
		if (StateTime > 2.f) { LastKnown = P->FeetPosition(); StateTime = 0.f; }
		break;
	case EState::Alert:
		Face(P->FeetPosition(), Dt * 8.f);
		if (StateTime > ReactDelay) { State = EState::Attack; StateTime = 0.f; BurstLeft = 0; Cooldown = 0.f; }
		break;
	case EState::Attack:
		if (!bSees) { State = EState::Search; StateTime = 0.f; ReleaseToken(); break; }
		Face(P->FeetPosition(), Dt * 10.f);
		if (Dist > 4500.f) Move = MoveToward(P->FeetPosition(), Dt, 0.6f);
		Shoot(Dt, Dist);
		break;
	case EState::Search:
		if (bSees) { State = EState::Alert; StateTime = 0.f; break; }
		Move = MoveToward(LastKnown, Dt, 1.1f);
		if (StateTime > 6.f || FVector::Dist2D(GetActorLocation(), LastKnown) < 200.f)
		{
			State = EState::Advance; StateTime = 0.f; LastKnown = P->FeetPosition();
		}
		break;
	}
	Animate(Move, Dt);
}

void ALOSoldier::Shoot(float Dt, float Dist)
{
	ALOPlayer* P = Player.Get();
	Cooldown -= Dt;
	if (Cooldown > 0.f || !P) return;
	if (BurstLeft <= 0)
	{
		if (Magazine <= 0) { Magazine = 30; Cooldown = 2.2f; return; }
		if (!bHasToken)
		{
			if (TokensFree <= 0) { Cooldown = 0.3f; return; }
			TokensFree--; bHasToken = true;
		}
		BurstLeft = 3 + FMath::RandRange(0, 2);
	}
	NextShot -= Dt;
	if (NextShot > 0.f) return;
	NextShot = 0.11f;
	BurstLeft--; Magazine--;
	if (BurstLeft <= 0) { Cooldown = 0.9f + FMath::FRand() * 1.1f; ReleaseToken(); }
	LastShot = GetWorld()->GetTimeSeconds();

	// hit chance: falls with distance, a fast-moving or crouching player, and the first shots always miss
	const float DistM = Dist / 100.f;
	float Chance = 0.5f * Accuracy - DistM * 0.006f - (P->Speed2D() > 600.f ? 0.16f : 0.f) - (P->IsCrouchedNow() ? 0.1f : 0.f);
	Chance = FMath::Clamp(Chance, 0.05f, 0.55f);
	const bool bHit = EngagementShots >= 2 && FMath::FRand() < Chance;
	EngagementShots++;
	FVector Target = P->HeadPosition() - FVector(0, 0, 35.f);
	if (!bHit) Target += FVector(FMath::FRand() - 0.5f, FMath::FRand() - 0.5f, FMath::FRand() - 0.3f) * FMath::Lerp(150.f, 350.f, FMath::Clamp(DistM / 60.f, 0.f, 1.f));
	const FVector From = Muzzle->GetComponentLocation();
	ALOFx::Tracer(GetWorld(), From, Target, FLinearColor(1.f, 0.55f, 0.25f), 1.6f, 0.06f);
	LOVfx::Muzzle(GetWorld(), From, (Target - From).GetSafeNormal());
	LOSound::PlayAt(this, "enemy", From, 0.7f);
	if (bHit) P->ApplyHit(Damage, GetActorLocation());
}

void ALOSoldier::Face(const FVector& Pt, float Rate)
{
	FVector D = Pt - GetActorLocation();
	D.Z = 0.f;
	if (D.SizeSquared() < 1.f) return;
	// turn part of the way, through the shorter side
	const float WantYaw = D.Rotation().Yaw;
	const float Delta = FRotator::NormalizeAxis(WantYaw - GetActorRotation().Yaw);
	SetActorRotation(FRotator(0.f, GetActorRotation().Yaw + Delta * FMath::Clamp(Rate, 0.f, 1.f), 0.f));
}

// Steering: head for the goal; if a wall is ahead, try angles to the side and keep that for a moment
float ALOSoldier::MoveToward(const FVector& Goal, float Dt, float Pace)
{
	FVector To = Goal - GetActorLocation();
	To.Z = 0.f;
	if (To.Size() < 150.f) return 0.f;
	FVector Want = To.GetSafeNormal();
	// round the buildings, by the campus walking map
	FVector Way;
	if (const ALOCampus* Map = Campus.Get()) if (Map->FlowDir(GetActorLocation(), Way)) Want = Way;
	// not on each other's heels
	if (const ALOGameMode* Gm = GetWorld()->GetAuthGameMode<ALOGameMode>())
		for (const ALOSoldier* O : Gm->Soldiers)
		{
			if (!IsValid(O) || O == this || !O->IsAlive()) continue;
			const FVector Away = GetActorLocation() - O->GetActorLocation();
			const float D = Away.Size2D();
			if (D < 260.f) Want += (D > 5.f ? Away.GetSafeNormal2D() : FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), 0.f)) * (1.f - D / 260.f) * 0.8f;
		}
	Want = Want.GetSafeNormal2D();
	SteerTime -= Dt;
	if (SteerTime <= 0.f || Blocked(Steer)) Steer = Want;
	if (Blocked(Steer))
	{
		for (float A : { 40.f, -40.f, 80.f, -80.f, 120.f, -120.f })
		{
			const FVector Alt = FRotator(0, A, 0).RotateVector(Want);
			if (!Blocked(Alt)) { Steer = Alt; SteerTime = 0.8f; break; }
		}
	}
	FVector Step = GetActorLocation() + Steer * Speed * Pace * Dt;
	if (ALOCampus* Cp = Campus.Get())
	{
		if (Cp->InsideBuildingUE(Step)) { SteerTime = 0.f; return 0.f; }
	}
	FHitResult G;
	if (GetWorld()->LineTraceSingleByObjectType(G, Step + FVector(0, 0, 200), Step - FVector(0, 0, 400), WorldOnly())) Step.Z = G.ImpactPoint.Z;
	else if (ALOCampus* Cp = Campus.Get()) Step.Z = Cp->GroundZ(Step);
	SetActorLocation(Step);
	Face(Step + Steer * 100.f, Dt * 6.f);
	return Speed * Pace;
}

bool ALOSoldier::Blocked(const FVector& Dir) const
{
	if (Dir.SizeSquared() < 0.01f) return true;
	const FVector From = GetActorLocation() + FVector(0, 0, 100);
	FHitResult Hit;
	return GetWorld()->SweepSingleByObjectType(Hit, From, From + Dir.GetSafeNormal() * 160.f, FQuat::Identity, WorldOnly(), FCollisionShape::MakeSphere(35.f));
}

void ALOSoldier::Animate(float SpeedNow, float Dt)
{
	TipS.Step(SpeedNow > 420.f ? -6.f : SpeedNow > 20.f ? -2.f : 0.f, Dt, 3.5f, 0.5f);
	RollS.Step(0.f, Dt, 3.5f, 0.5f);
	Body->SetRelativeRotation(FRotator(TipS.X, 0.f, RollS.X));
	if (Skel)
	{
		const bool bFiring = GetWorld()->GetTimeSeconds() - LastShot < 0.25f;
		PlayAnim(SpeedNow > 420.f ? EAnim::Run : SpeedNow > 20.f ? EAnim::Walk : bFiring ? EAnim::Shoot : EAnim::Idle);
		return;
	}
	WalkPhase += Dt * SpeedNow / 100.f * 2.6f;
	const float Swing = SpeedNow > 10.f ? FMath::Sin(WalkPhase) * 32.f : 0.f;
	LegL->SetRelativeRotation(FRotator(Swing, 0, 0));
	LegR->SetRelativeRotation(FRotator(-Swing, 0, 0));
	Body->SetRelativeLocation(FVector(0, 0, SpeedNow > 10.f ? FMath::Abs(FMath::Sin(WalkPhase)) * 5.f : 0.f));
}
