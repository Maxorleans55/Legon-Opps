#include "LOPlayer.h"
#include "LOCommon.h"
#include "LOFx.h"
#include "LOGameMode.h"
#include "LOGunModel.h"
#include "LOSoldier.h"
#include "LOSound.h"
#include "LOStudents.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/ConfigCacheIni.h"
#include "CoreGlobals.h"

// Mid "military" time-to-kill: a rifle body kill takes 3 hits (0.18 s), one headshot plus one body shot also kills.
const FLOWeapon ALOPlayer::Weapons[3] = {
	{ TEXT("M-16 Rifle"), 34, 2.5f, 11.f, 3000, 7000, 0.6f, 1, 30, 150, 2.1f, 1.8f, 0.12f, 0.35f, 4.f, 0.75f, 0.25f, 42.f, true, TEXT("rifle"), TEXT("AssaultRifle2_1"), 78.f },
	{ TEXT("Pump Shotgun"), 14, 1.5f, 1.25f, 800, 2500, 0.2f, 8, 6, 36, 2.8f, 5.f, 3.5f, 0.f, 5.f, 4.5f, 0.6f, 52.f, false, TEXT("shotgun"), TEXT("Shotgun_1"), 82.f },
	{ TEXT("Sidearm"), 40, 2.5f, 5.f, 2000, 4500, 0.5f, 1, 12, 72, 1.4f, 1.1f, 0.1f, 0.5f, 3.f, 1.6f, 0.3f, 50.f, false, TEXT("pistol"), TEXT("Pistol_1"), 20.f },
};

namespace
{
	// The gun is drawn at 30% size and 30% distance: from the eye it looks the same, but it stays inside the
	// player's capsule, so it never pokes through walls (no second camera or special material needed).
	constexpr float ViewScale = 0.3f;
	constexpr float Sensitivity = 1.1f;    // degrees per mouse unit at hip
	constexpr float StandEye = 72.f, CrouchEye = 40.f;
}

// ------------------------------------------------------------------------------------------------ aim settings
FLOAimPrefs& FLOAimPrefs::Get()
{
	static FLOAimPrefs P;
	static bool bRead = false;
	if (!bRead && GConfig)
	{
		bRead = true;
		const TCHAR* Sec = TEXT("LegonOps");
		GConfig->GetInt(Sec, TEXT("AimSpeed"), P.Speed, GGameUserSettingsIni);
		GConfig->GetInt(Sec, TEXT("AdsSpeed"), P.AdsSpeed, GGameUserSettingsIni);
		GConfig->GetInt(Sec, TEXT("AimAssist"), P.Assist, GGameUserSettingsIni);
		GConfig->GetBool(Sec, TEXT("ToggleAds"), P.bToggleAds, GGameUserSettingsIni);
		GConfig->GetBool(Sec, TEXT("AutoFire"), P.bAutoFire, GGameUserSettingsIni);
		GConfig->GetBool(Sec, TEXT("MotionBlur"), P.bBlur, GGameUserSettingsIni);
		P.Speed = FMath::Clamp(P.Speed, 1, 10); P.AdsSpeed = FMath::Clamp(P.AdsSpeed, 1, 10); P.Assist = FMath::Clamp(P.Assist, 0, 2);
	}
	return P;
}

void FLOAimPrefs::Save() const
{
	if (!GConfig) return;
	const TCHAR* Sec = TEXT("LegonOps");
	GConfig->SetInt(Sec, TEXT("AimSpeed"), Speed, GGameUserSettingsIni);
	GConfig->SetInt(Sec, TEXT("AdsSpeed"), AdsSpeed, GGameUserSettingsIni);
	GConfig->SetInt(Sec, TEXT("AimAssist"), Assist, GGameUserSettingsIni);
	GConfig->SetBool(Sec, TEXT("ToggleAds"), bToggleAds, GGameUserSettingsIni);
	GConfig->SetBool(Sec, TEXT("AutoFire"), bAutoFire, GGameUserSettingsIni);
	GConfig->SetBool(Sec, TEXT("MotionBlur"), bBlur, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

ALOPlayer::ALOPlayer()
{
	PrimaryActorTick.bCanEverTick = true;
	GetCapsuleComponent()->InitCapsuleSize(35.f, 90.f);
	bUseControllerRotationYaw = bUseControllerRotationPitch = bUseControllerRotationRoll = false;
	GetMesh()->SetVisibility(false);

	UCharacterMovementComponent* M = GetCharacterMovement();
	M->bOrientRotationToMovement = false;
	M->MaxWalkSpeed = 520.f;
	M->MaxWalkSpeedCrouched = 280.f;
	M->MaxAcceleration = 4000.f;
	M->BrakingDecelerationWalking = 3000.f;
	M->GroundFriction = 8.f;
	M->AirControl = 0.3f;
	M->GravityScale = 2.45f;            // 24 m/s2, like the Unity version: snappy jumps
	M->JumpZVelocity = 730.f;           // about 1.1 m jump
	M->MaxStepHeight = 45.f;
	M->SetWalkableFloorAngle(50.f);
	M->GetNavAgentPropertiesRef().bCanCrouch = true;
	M->SetCrouchedHalfHeight(58.f);

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0, 0, StandEye));
	Camera->bUsePawnControlRotation = false;
	Camera->SetFieldOfView(95.f);
}

void ALOPlayer::BeginPlay()
{
	Super::BeginPlay();
	BuildView();
}

ALOGameMode* ALOPlayer::Game() const { return GetWorld() ? GetWorld()->GetAuthGameMode<ALOGameMode>() : nullptr; }

bool ALOPlayer::Down(const FKey& K) const
{
	const APlayerController* Pc = Cast<APlayerController>(GetController());
	return Pc && Pc->IsInputKeyDown(K);
}

bool ALOPlayer::Pressed(const FKey& K) const
{
	const APlayerController* Pc = Cast<APlayerController>(GetController());
	return Pc && Pc->WasInputKeyJustPressed(K);
}

FVector ALOPlayer::HeadPosition() const { return GetActorLocation() + FVector(0, 0, EyeZ); }
FVector ALOPlayer::FeetPosition() const { return GetActorLocation() - FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight()); }
float ALOPlayer::Speed2D() const { return GetVelocity().Size2D(); }

float ALOPlayer::HorizontalFov(float VerticalDeg) const
{
	float Aspect = 16.f / 9.f;
	if (GEngine && GEngine->GameViewport)
	{
		FVector2D Size;
		GEngine->GameViewport->GetViewportSize(Size);
		if (Size.Y > 1.f) Aspect = Size.X / Size.Y;
	}
	return FMath::RadiansToDegrees(2.f * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(VerticalDeg) * 0.5f) * Aspect));
}

// where the grip is, seen from the eye (the same numbers as VIEW in Tools/Blender/make_viewmodel.py)
FVector ALOPlayer::HipPos(int32 i) const { return i == 2 ? FVector(34.f, 7.f, -12.5f) : i == 1 ? FVector(34.f, 9.5f, -13.5f) : FVector(33.f, 9.5f, -18.5f); }
FVector ALOPlayer::AdsPos(int32 i) const { return FVector(i == 2 ? 34.f : i == 1 ? 22.f : 17.f, 0.f, -SightZ[i]); }

namespace
{
	/** The gun view is always seen through this lens (vertical degrees), whatever the camera's zoom: no stretched rifle */
	constexpr float ViewFov = 48.f;

	/** One moment of a movement: when (0..1), where, and which way it is turned */
	struct FLOKey { float T; FVector P; FRotator R; };

	template <int32 N> void Sample(const FLOKey (&Keys)[N], float T, FVector& P, FRotator& R)
	{
		int32 i = 0;
		while (i < N - 2 && T > Keys[i + 1].T) i++;
		const FLOKey& A = Keys[i];
		const FLOKey& B = Keys[i + 1];
		const float K = FMath::SmoothStep(0.f, 1.f, FMath::Clamp((T - A.T) / FMath::Max(0.001f, B.T - A.T), 0.f, 1.f));
		P = FMath::Lerp(A.P, B.P, K);
		R = FMath::Lerp(A.R, B.R, K);
	}

	/** 0 to 1 and back to 0 between From and To */
	float Hump(float T, float From, float To) { return T <= From || T >= To ? 0.f : FMath::Sin((T - From) / (To - From) * PI); }
}

/** Moves the left hand and the working parts, and tips the gun while the player reloads. All times are fractions of the reload */
void ALOPlayer::PoseHands(FVector& Pos, FRotator& Rot)
{
	const float Now = GetWorld()->GetTimeSeconds(), Since = Now - LastShot;
	const bool bLoad = ReloadLeft > 0.f;
	const float T = bLoad ? ReloadFraction() : 0.f;
	auto Cue = [&](float At, const TCHAR* Sound, float Tone, float Loud, float Knock)
	{
		if (!bLoad || ReloadWas >= At || T < At) return;
		LOSound::Play(this, Sound, Tone * FMath::FRandRange(0.96f, 1.04f), Loud);
		GunUpS.Knock(Knock, 6.f);
	};
	FVector Hand = FVector::ZeroVector, Part = FVector::ZeroVector, P = FVector::ZeroVector;
	FRotator HandR = FRotator::ZeroRotator, R = FRotator::ZeroRotator;

	if (Current == 0)
	{
		if (bLoad)
		{
			// the rifle comes up and over so the magazine well faces the eye; the hand pulls the magazine, fetches a full one,
			// seats it, slaps it and goes back to the handguard
			static const FLOKey Gun[] = { { 0.f, FVector::ZeroVector, FRotator::ZeroRotator }, { 0.16f, FVector(2, -3, 5), FRotator(13, -7, 22) }, { 0.60f, FVector(2, -3.4f, 5.4f), FRotator(15, -8, 25) },
				{ 0.80f, FVector(1, -2, 3.5f), FRotator(9, -4, 12) }, { 1.f, FVector::ZeroVector, FRotator::ZeroRotator } };
			static const FLOKey Arm[] = { { 0.f, FVector::ZeroVector, FRotator::ZeroRotator }, { 0.08f, FVector(-1, -3, -3), FRotator::ZeroRotator }, { 0.20f, FVector(-4, 0, -9), FRotator::ZeroRotator }, { 0.25f, FVector(-4, 0, -9), FRotator::ZeroRotator },
				{ 0.40f, FVector(-9, -9, -36), FRotator::ZeroRotator }, { 0.46f, FVector(-9, -9, -36), FRotator::ZeroRotator }, { 0.60f, FVector(-4.5f, -0.6f, -11.5f), FRotator::ZeroRotator }, { 0.65f, FVector(-4, 0, -9), FRotator::ZeroRotator },
				{ 0.72f, FVector(-4, -1, -14), FRotator::ZeroRotator }, { 0.77f, FVector(-4, 0, -9), FRotator::ZeroRotator }, { 0.92f, FVector::ZeroVector, FRotator::ZeroRotator }, { 1.f, FVector::ZeroVector, FRotator::ZeroRotator } };
			Sample(Gun, T, P, R);
			Sample(Arm, T, Hand, HandR);
			if (T > 0.25f && T < 0.65f) Part = Hand - FVector(-4, 0, -9);
			Cue(0.02f, TEXT("cloth"), 1.f, 0.35f, 0.f); Cue(0.25f, TEXT("magout"), 1.f, 0.7f, -1.5f); Cue(0.65f, TEXT("magin"), 1.f, 0.8f, 2.5f); Cue(0.77f, TEXT("magin"), 1.35f, 0.55f, 2.f);
		}
	}
	else if (Current == 1)
	{
		// after every shot the pump goes back and forward, with the hand on it
		float Pump = 0.f;
		if (!bPumped && !bLoad && Since > 0.20f)
		{
			Pump = Hump(Since, 0.20f, 0.56f);
			P.X -= 1.2f * Pump; R.Pitch += 5.f * Pump; R.Roll -= 4.f * Pump;
			if (ReloadWas < 0.5f && Since > 0.26f) { ReloadWas = 1.f; LOSound::Play(this, TEXT("rack"), 0.95f, 0.7f); }
			else if (ReloadWas < 1.5f && Since > 0.46f) { ReloadWas = 2.f; LOSound::Play(this, TEXT("rack"), 1.15f, 0.7f); GunUpS.Knock(-2.f, 6.f); }
			if (Since > 0.56f) bPumped = true;
		}
		if (bLoad)
		{
			static const FLOKey Gun[] = { { 0.f, FVector::ZeroVector, FRotator::ZeroRotator }, { 0.12f, FVector(1, -3, 4), FRotator(12, -6, 26) }, { 0.80f, FVector(1, -3, 4.4f), FRotator(13, -7, 27) },
				{ 0.90f, FVector(0, -1, 2), FRotator(6, -2, 5) }, { 1.f, FVector::ZeroVector, FRotator::ZeroRotator } };
			Sample(Gun, T, P, R);
			const FVector Port(-13.f, 0.f, 1.f), Pouch(-22.f, -8.f, -24.f);
			constexpr float First = 0.10f, Each = 0.17f;   // four shells, one after the other
			if (T < First) Hand = FMath::Lerp(FVector::ZeroVector, Pouch, FMath::SmoothStep(0.f, First, T));
			else if (T < First + Each * 4.f)
			{
				const float K = FMath::Frac((T - First) / Each);
				Hand = K < 0.42f ? FMath::Lerp(Pouch, Port, FMath::SmoothStep(0.f, 0.42f, K)) : K < 0.60f ? Port + FVector(3.f * (K - 0.42f) / 0.18f, 0, 0) : FMath::Lerp(Port + FVector(3, 0, 0), Pouch, FMath::SmoothStep(0.60f, 1.f, K));
			}
			else Hand = FMath::Lerp(Pouch, FVector::ZeroVector, FMath::SmoothStep(First + Each * 4.f, 0.87f, T));
			for (int32 i = 0; i < 4; i++) Cue(First + Each * (i + 0.42f), TEXT("shell"), 1.f, 0.7f, 1.2f);
			Pump = Hump(T, 0.88f, 0.99f);
			Cue(0.90f, TEXT("rack"), 0.95f, 0.7f, 0.f); Cue(0.96f, TEXT("rack"), 1.15f, 0.7f, -2.f);
			bPumped = true;
		}
		bool bRound = false;
		if (bLoad && !bThird && T >= 0.10f && T < 0.78f) bRound = FMath::Frac((T - 0.10f) / 0.17f) < 0.56f;
		for (UStaticMeshComponent* C : { Shell.Get(), ShellBase.Get() }) if (C) C->SetVisibility(bRound);
		Part.X = -8.5f * Pump;
		Hand += Part;
	}
	else
	{
		float Slide = Hump(Since, 0.f, 0.13f);
		if (InMag[2] == 0 && (!bLoad || T < 0.80f)) Slide = 1.f;   // locked back on an empty magazine
		FVector Mag = FVector::ZeroVector;
		if (bLoad)
		{
			static const FLOKey Gun[] = { { 0.f, FVector::ZeroVector, FRotator::ZeroRotator }, { 0.16f, FVector(-1, -2, 4), FRotator(16, -6, 20) }, { 0.64f, FVector(-1, -2, 4.4f), FRotator(17, -7, 22) },
				{ 0.82f, FVector(-1, -1, 2), FRotator(8, -3, 5) }, { 1.f, FVector::ZeroVector, FRotator::ZeroRotator } };
			static const FLOKey Arm[] = { { 0.f, FVector::ZeroVector, FRotator::ZeroRotator }, { 0.24f, FVector(-8, -7, -24), FRotator::ZeroRotator }, { 0.36f, FVector(-8, -7, -24), FRotator::ZeroRotator }, { 0.58f, FVector(-3, 1, -10.5f), FRotator::ZeroRotator },
				{ 0.64f, FVector(-1.5f, 1, -5.5f), FRotator::ZeroRotator }, { 0.70f, FVector(-1.5f, 1, -5.5f), FRotator::ZeroRotator }, { 0.86f, FVector::ZeroVector, FRotator::ZeroRotator }, { 1.f, FVector::ZeroVector, FRotator::ZeroRotator } };
			Sample(Gun, T, P, R);
			Sample(Arm, T, Hand, HandR);
			if (T > 0.14f && T < 0.38f) { const float K = (T - 0.14f) / 0.24f; Mag = FVector(-6.f * K, 0.f, -10.f * K - 42.f * K * K); }   // the old one drops out
			else if (T >= 0.38f && T < 0.64f) Mag = Hand - FVector(-1.5f, 1, -5.5f);
			Cue(0.14f, TEXT("magout"), 1.2f, 0.6f, 0.f); Cue(0.64f, TEXT("magin"), 1.2f, 0.75f, 2.5f); Cue(0.80f, TEXT("rack"), 1.25f, 0.6f, -1.5f);
		}
		if (PistolMag) PistolMag->SetRelativeLocation(Mag);
		Part.X = -3.2f * Slide;
	}
	if (LeftArm[Current]) LeftArm[Current]->SetRelativeLocationAndRotation(Hand, HandR);
	if (Mover[Current]) Mover[Current]->SetRelativeLocation(Part);
	if (Current != 1 || bLoad) ReloadWas = T;
	Pos += P;
	Rot += R;
}

// ------------------------------------------------------------------------------------------------ view model
void ALOPlayer::BuildView()
{
	if (bBuilt) return;
	bBuilt = true;
	Student = LOStudents::Selected();
	ViewRoot = NewObject<USceneComponent>(this, TEXT("ViewRoot"));
	ViewRoot->SetupAttachment(Camera);
	ViewRoot->SetRelativeScale3D(FVector(ViewScale));
	ViewRoot->RegisterComponent();
	ViewPivot = NewObject<USceneComponent>(this, TEXT("ViewPivot"));
	ViewPivot->SetupAttachment(ViewRoot);
	ViewPivot->RegisterComponent();
	// a soft light from over the left shoulder that only the gun and the hands get: black rifles show their shape in the shade too
	ViewLight = NewObject<UPointLightComponent>(this);
	ViewLight->SetupAttachment(Camera);
	ViewLight->SetRelativeLocation(FVector(-14.f, -22.f, 24.f));
	ViewLight->SetIntensityUnits(ELightUnits::Candelas);
	ViewLight->SetIntensity(0.6f);
	ViewLight->SetAttenuationRadius(140.f);
	ViewLight->SetSourceRadius(9.f);
	ViewLight->SetLightColor(FLinearColor(0.94f, 0.97f, 1.f));
	ViewLight->SetCastShadows(false);
	ViewLight->SetLightingChannels(false, true, false);
	ViewLight->RegisterComponent();
	for (int32 i = 0; i < 3; i++) BuildModel(i);
	BodyRoot = NewObject<USceneComponent>(this, TEXT("BodyRoot"));
	BodyRoot->SetupAttachment(GetCapsuleComponent());
	BodyRoot->RegisterComponent();
	Body = LOStudents::Build(this, BodyRoot, Student);
	if (Body)
	{
		Body->bCastHiddenShadow = true;   // in first person you still see your own shadow
		for (int32 i = 0; i < 3; i++)
		{
			USceneComponent* Tip = nullptr;
			BodyGuns[i] = LOStudents::AttachGun(this, Body, i, Tip);
			BodyMuzzles[i] = Tip;
		}
	}
	bThird = Body && LOStudents::ThirdPerson();
	CamBlend = bThird ? 1.f : 0.f;

	Flash = LO::AddShape(this, ViewRoot, LO::Sphere(), FVector::ZeroVector, FVector(8.f, 5.f, 5.f), FLinearColor(1.f, 0.7f, 0.3f), FRotator::ZeroRotator, false);
	if (UMaterialInterface* Glow = LO::GlowBase())
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Glow, this);
		M->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.6f, 0.22f));
		M->SetScalarParameterValue(TEXT("Intensity"), 14.f);
		Flash->SetMaterial(0, M);
	}
	Flash->SetVisibility(false);
	FlashLight = NewObject<UPointLightComponent>(this);
	FlashLight->SetupAttachment(ViewRoot);
	FlashLight->SetIntensityUnits(ELightUnits::Candelas);
	FlashLight->SetIntensity(8.f);
	FlashLight->SetAttenuationRadius(500.f);
	FlashLight->SetLightColor(FLinearColor(1.f, 0.8f, 0.5f));
	FlashLight->SetCastShadows(false);
	FlashLight->SetVisibility(false);
	FlashLight->RegisterComponent();
	ShowModel();
}

void ALOPlayer::BuildModel(int32 i)
{
	USceneComponent* Root = NewObject<USceneComponent>(this);
	Root->SetupAttachment(ViewPivot);
	Root->RegisterComponent();
	USceneComponent* Mz = NewObject<USceneComponent>(this);
	Mz->SetupAttachment(Root);
	Mz->RegisterComponent();
	Models[i] = Root;
	Muzzles[i] = Mz;

	const TCHAR* Kinds[3] = { TEXT("Rifle"), TEXT("Shotgun"), TEXT("Pistol") };
	const TCHAR* Moves[3] = { TEXT("Mag"), TEXT("Pump"), TEXT("Slide") };
	const FString Kind = Kinds[i];
	if (UStaticMeshComponent* Gun = LOStudents::ViewPart(this, Root, TEXT("LegonGun_") + Kind + TEXT("_Body")))
	{
		bNewView = true;
		Mover[i] = LOStudents::ViewPart(this, Root, TEXT("LegonGun_") + Kind + TEXT("_") + Moves[i]);
		if (i == 2) PistolMag = LOStudents::ViewPart(this, Root, TEXT("LegonGun_Pistol_Mag"));
		LeftArm[i] = LOStudents::ViewPart(this, Root, FString::Printf(TEXT("LegonView%d_%s_L"), Student + 1, *Kind));
		LOStudents::ViewPart(this, Root, FString::Printf(TEXT("LegonView%d_%s_R"), Student + 1, *Kind));
		if (i == 1 && LeftArm[1])
		{
			Shell = LO::AddShape(this, LeftArm[1], LO::Cylinder(), FVector(27.f, -0.5f, -2.4f), FVector(1.9f, 1.9f, 5.f), FLinearColor(0.42f, 0.03f, 0.02f), FRotator(90.f, 0.f, 0.f), false);
			ShellBase = LO::AddShape(this, LeftArm[1], LO::Cylinder(), FVector(24.f, -0.5f, -2.4f), FVector(2.05f, 2.05f, 1.2f), FLinearColor(0.62f, 0.42f, 0.13f), FRotator(90.f, 0.f, 0.f), false);
		}
		Mz->SetRelativeLocation(i == 0 ? FVector(54.5f, 0, 9.5f) : i == 1 ? FVector(59.8f, 0, 4.2f) : FVector(16.f, 0, 6.3f));
		return;
	}
	LOStudents::AttachArms(this, Root, i, Student);
	FVector Muzzle;
	float Top;
	if (LOGunModel::Spawn(this, Root, Weapons[i].Model, Weapons[i].ModelLength, Muzzle, Top))
	{
		Mz->SetRelativeLocation(Muzzle);
		SightZ[i] = FMath::Max(5.f, Top - 1.2f);
		return;
	}
	// fallback: guns built from boxes (if the model files are missing)
	const FLinearColor Metal(0.03f, 0.03f, 0.035f), Dark(0.015f, 0.015f, 0.015f), Wood(0.2f, 0.09f, 0.04f);
	if (i == 0)
	{
		LO::AddBox(this, Root, FVector(5, 0, 0), FVector(42, 7, 9), Metal, FRotator::ZeroRotator, false);
		LO::AddBox(this, Root, FVector(55, 0, 1.5f), FVector(60, 3.5f, 3.5f), Dark, FRotator::ZeroRotator, false);
		LO::AddBox(this, Root, FVector(-28, 0, -2), FVector(24, 6, 10), Dark, FRotator::ZeroRotator, false);
		LO::AddBox(this, Root, FVector(6, 0, -12), FVector(6, 5, 16), Dark, FRotator::ZeroRotator, false);
		Mz->SetRelativeLocation(FVector(85, 0, 1.5f));
	}
	else if (i == 1)
	{
		LO::AddBox(this, Root, FVector(5, 0, 0), FVector(32, 7.5f, 9), Metal, FRotator::ZeroRotator, false);
		LO::AddBox(this, Root, FVector(50, 0, 2), FVector(62, 4, 4), Dark, FRotator::ZeroRotator, false);
		LO::AddBox(this, Root, FVector(42, 0, -3), FVector(22, 6, 5), Wood, FRotator::ZeroRotator, false);
		LO::AddBox(this, Root, FVector(-27, 0, -2), FVector(26, 5.5f, 9), Wood, FRotator::ZeroRotator, false);
		Mz->SetRelativeLocation(FVector(82, 0, 2));
	}
	else
	{
		LO::AddBox(this, Root, FVector(6, 0, 2), FVector(20, 4.5f, 5.5f), Metal, FRotator::ZeroRotator, false);
		LO::AddBox(this, Root, FVector(-1, 0, -6), FVector(6, 4, 12), Dark, FRotator::ZeroRotator, false);
		Mz->SetRelativeLocation(FVector(17, 0, 2.5f));
	}
}

void ALOPlayer::ShowModel()
{
	for (int32 i = 0; i < 3; i++)
	{
		if (Models[i]) Models[i]->SetVisibility(i == Current && !bThird, true);
		if (BodyGuns[i]) BodyGuns[i]->SetVisibility(i == Current && bThird, true);
	}
	for (UStaticMeshComponent* C : { Shell.Get(), ShellBase.Get() }) if (C) C->SetVisibility(false);
	if (Body) Body->SetVisibility(bThird, false);
}

void ALOPlayer::SetThird(bool bOn)
{
	bThird = bOn && Body;
	ShowModel();
}

// ------------------------------------------------------------------------------------------------ third-person body
void ALOPlayer::AnimateBody(float Dt)
{
	if (!Body) return;
	BodyRoot->SetRelativeLocation(FVector(0, 0, -GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
	ULOStudentAnim* A = Cast<ULOStudentAnim>(Body->GetAnimInstance());
	if (!A) return;
	A->Upper = ELOClip::None;
	A->UpperFraction = -1.f;
	A->Rate = 1.f;
	if (!IsAlive()) { A->Lower = ELOClip::Death; A->AimPitch = A->AimYaw = A->AimRoll = 0.f; BodyRoot->SetRelativeRotation(FRotator(0, BodyYaw - GetActorRotation().Yaw, 0)); return; }

	const FVector V = FRotator(0, Yaw, 0).UnrotateVector(GetVelocity());
	const float Speed = V.Size2D();
	const bool bLow = IsCrouchedNow();
	// The hips and the chest are two things. Moving: the hips turn towards where the feet are going, up to 50 degrees,
	// while the chest stays on the crosshair. Standing: the feet stay planted until the aim is far enough round, then step.
	const float Off = FMath::RadiansToDegrees(FMath::Atan2(V.Y, V.X));   // direction of travel, 0 is forwards
	const bool bBack = FMath::Abs(Off) > 112.f, bSide = !bBack && FMath::Abs(Off) > 66.f;
	const bool bAir = GetCharacterMovement()->IsFalling();
	float TurnStep = 0.f;
	if (Speed >= 30.f || bAir)
	{
		bTurning = false;
		const float Hips = bAir || bSide ? 0.f : FMath::Clamp(bBack ? FRotator::NormalizeAxis(Off + 180.f) : Off, -50.f, 50.f);
		BodyYaw += FMath::FindDeltaAngleDegrees(BodyYaw, Yaw + Hips) * FMath::Min(1.f, Dt * 9.f);
	}
	else
	{
		const float Behind = FMath::FindDeltaAngleDegrees(BodyYaw, Yaw);
		if (FMath::Abs(Behind) > (Aim > 0.5f ? 32.f : 52.f)) bTurning = true;
		if (bTurning)
		{
			TurnStep = FMath::Sign(Behind);
			BodyYaw += TurnStep * FMath::Min(FMath::Abs(Behind), FMath::Max(240.f, FMath::Abs(Behind) * 5.f) * Dt);
			if (FMath::Abs(FMath::FindDeltaAngleDegrees(BodyYaw, Yaw)) < 3.f) bTurning = false;
		}
	}
	float Twist = FMath::FindDeltaAngleDegrees(BodyYaw, Yaw);
	if (FMath::Abs(Twist) > 58.f) { BodyYaw += Twist - FMath::Sign(Twist) * 58.f; Twist = FMath::Sign(Twist) * 58.f; }   // the waist only goes so far
	const float SlideBack = SlideLeft > 0.f ? 14.f : 0.f;
	const float C1 = FMath::Cos(FMath::DegreesToRadians(Twist)), S1 = FMath::Sin(FMath::DegreesToRadians(Twist));   // lean is worked out along the aim; the hips are turned
	BodyRoot->SetRelativeRotation(FRotator(-(LeanFwdS.X * C1 - LeanSideS.X * S1) + SlideBack, BodyYaw - GetActorRotation().Yaw, LeanSideS.X * C1 + LeanFwdS.X * S1));

	// steps per second follow the real speed, so the feet do not skate (cm covered by one full cycle of each clip)
	if (bAir) A->Lower = ELOClip::Jump;
	else if (Speed < 30.f && TurnStep != 0.f) { A->Lower = bLow ? ELOClip::CrouchWalk : ELOClip::Strafe; A->Rate = TurnStep * 0.9f; }
	else if (Speed < 30.f) A->Lower = bLow ? ELOClip::Crouch : ELOClip::Idle;
	else if (bLow) { A->Lower = ELOClip::CrouchWalk; A->Rate = FMath::Clamp(Speed / 105.f, 0.6f, 2.4f) * (bBack ? -1.f : 1.f); }
	else if (bSprinting) { A->Lower = ELOClip::Run; A->Rate = FMath::Clamp(Speed / 500.f, 0.8f, 1.8f); }
	else if (bSide) { A->Lower = ELOClip::Strafe; A->Rate = FMath::Clamp(Speed / 200.f, 0.7f, 2.3f) * (V.Y > 0.f ? 1.f : -1.f); }
	else { A->Lower = ELOClip::Walk; A->Rate = FMath::Clamp(Speed / 230.f, 0.7f, 2.3f) * (bBack ? -1.f : 1.f); }

	const bool bPistol = Current == 2;
	if (ReloadLeft > 0.f)
	{
		A->Upper = bPistol ? ELOClip::PistolReload : ELOClip::Reload;
		A->UpperFraction = 1.f - ReloadLeft / Weapons[Current].Reload;
	}
	else if (bPistol) A->Upper = ELOClip::Pistol;
	const float WantPitch = bSprinting ? 0.f : FMath::Clamp(Pitch, -55.f, 55.f);
	AimPitchNow = FMath::FInterpTo(AimPitchNow, WantPitch, Dt, 22.f);
	A->AimPitch = AimPitchNow + KickS.X + FlinchPitchS.X;   // recoil and flinches push the chest and the rifle together
	A->AimYaw = (bSprinting ? Twist * 0.6f : Twist) + FlinchYawS.X;
	A->AimRoll = FlinchRollS.X;

	// a foot comes down twice in every cycle: the sound, the camera bob and the legs all use the same clock
	const float Phase = Speed > 60.f ? A->StepPhase() : -1.f;
	if (Phase >= 0.f && StepWas >= 0.f && int32(Phase * 2.f) != int32(StepWas * 2.f) && !bLow)
		LOSound::Play(this, "step", FMath::FRandRange(0.9f, 1.1f), bSprinting ? 0.42f : Aim > 0.5f ? 0.12f : 0.24f);
	StepWas = Phase;
	const float Big = Phase < 0.f || bLow ? 0.f : (bSprinting ? 1.f : 0.4f) * (1.f - Aim * 0.8f);
	StepBob = FMath::FInterpTo(StepBob, Phase < 0.f ? 0.f : -FMath::Abs(FMath::Cos(Phase * 2.f * PI)) * Big, Dt, 24.f);
	StepRoll = FMath::FInterpTo(StepRoll, Phase < 0.f ? 0.f : FMath::Sin(Phase * 2.f * PI) * Big, Dt, 24.f);
}

FVector ALOPlayer::AimDirection(const FVector& From) const
{
	if (CamBlend <= 0.01f) return Camera->GetForwardVector();
	// start level with the player, so nothing between the camera and the player's back is hit
	const FVector Cam = Camera->GetComponentLocation(), Fwd = Camera->GetForwardVector();
	const FVector Start = Cam + Fwd * FMath::Max(0.f, FVector::DotProduct(From - Cam, Fwd));
	FCollisionQueryParams Q(SCENE_QUERY_STAT(LOAim), false, this);
	FHitResult Hit;
	const FVector End = Start + Fwd * 25000.f;
	const FVector At = GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Q) ? Hit.ImpactPoint : End;
	return (At - From).SizeSquared() > 60.f * 60.f ? (At - From).GetSafeNormal() : Fwd;
}

// ------------------------------------------------------------------------------------------------ lifecycle
void ALOPlayer::Spawn(const FVector& Feet, float InYaw)
{
	BuildView();
	SetActorLocation(Feet + FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->StopMovementImmediately();
	UnCrouch();
	Yaw = BodyYaw = YawWas = InYaw; Pitch = AimPitchNow = 0.f;
	for (FLOSpring* Sp : { &KickS, &FlinchPitchS, &FlinchYawS, &FlinchRollS, &LeanFwdS, &LeanSideS, &LandS, &LagFwdS, &LagSideS, &SwayYawS, &SwayPitchS, &GunRollS, &GunBackS, &GunUpS, &GunSideS }) Sp->Reset();
	bPumped = true; ReloadWas = 0.f;
	VelWas = Accel = FVector::ZeroVector;
	bAdsOn = bAimWas = bAirWas = bTurning = false;
	SnapLeft = FireBuffer = FocusLeft = 0.f;
	Health = MaxHealth;
	DeadTime = 0.f;
	bGrenadeReady = false;
	Grenades = 3;
	for (int32 i = 0; i < 3; i++) { InMag[i] = Weapons[i].Mag; Reserve[i] = Weapons[i].Reserve; }
	Current = 0;
	ReloadLeft = SwitchLeft = RecoilPitch = RecoilYaw = Trauma = SlideLeft = 0.f;
	Spread = Weapons[0].HipSpread;
	ShotsFired = ShotsHit = 0;
	ShowModel();
	ApplyView(0.f);
}

void ALOPlayer::AddAmmo(int32 Fraction)
{
	for (int32 i = 0; i < 3; i++)
		Reserve[i] = FMath::Min(Weapons[i].Reserve * 2, Reserve[i] + FMath::Max(2, Weapons[i].Mag / Fraction));
}

void ALOPlayer::ApplyHit(float Damage, const FVector& From)
{
	if (!IsAlive()) return;
	Health = FMath::Max(0.f, Health - Damage);
	LastHurt = GetWorld()->GetTimeSeconds();
	AddTrauma(0.18f);
	{
		// the body gives way from the side the shot came from
		const FVector D = FRotator(0, Yaw, 0).UnrotateVector((GetActorLocation() - From).GetSafeNormal2D());
		const float Big = FMath::Clamp(Damage / 15.f, 0.5f, 2.f);
		FlinchPitchS.Knock(-D.X * 5.f * Big, 4.f);
		FlinchRollS.Knock(D.Y * 6.f * Big, 4.f);
		FlinchYawS.Knock(FMath::FRandRange(-5.f, 5.f) * Big, 4.f);
	}
	LOSound::Play(this, "hurt", FMath::FRandRange(0.9f, 1.1f), 0.7f);
	if (ALOGameMode* G = Game()) G->OnPlayerHurt(From);
	if (!IsAlive())
	{
		bControl = false;
		bGrenadeReady = false;
		SetThird(true);   // see the student go down
		if (ALOGameMode* G = Game()) G->OnPlayerDied();
	}
}

// ------------------------------------------------------------------------------------------------ per frame
void ALOPlayer::Tick(float Dt)
{
	Super::Tick(Dt);
	const float Now = GetWorld()->GetTimeSeconds();

	// muzzle flash: small, just past the barrel tip; hidden when looking down the sights (only a faint light)
	FlashLeft -= Dt;
	const bool bFlash = FlashLeft > 0.f;
	if (!IsAlive()) DeadTime += Dt;
	if (Flash && FlashLight)
	{
		Flash->SetVisibility(false);   // the flame pictures (LOVfx) replaced the glowing blob
		FlashLight->SetVisibility(bFlash);
		FlashLight->SetIntensity(Aim < 0.5f ? 8.f : 3.f);
		if (bFlash && GunTip())
		{
			const FVector Fwd = GunTip()->GetForwardVector();
			Flash->SetWorldLocation(GunTip()->GetComponentLocation() + Fwd * 0.6f);
			Flash->SetRelativeScale3D(FVector(0.16f, 0.07f, 0.07f) * FMath::FRandRange(0.8f, 1.25f));
			Flash->SetWorldRotation(FRotator(Fwd.Rotation().Pitch, Fwd.Rotation().Yaw, FMath::FRand() * 360.f));
			FlashLight->SetWorldLocation(GunTip()->GetComponentLocation() + Fwd * 40.f);
		}
	}

	TickMotion(Dt);
	FocusLeft -= Dt;
	if (!bControl || !IsAlive()) { bOnHostile = bBlocked = false; bGrenadeReady = false; AimAt = nullptr; FocusLeft = 0.f; ApplyView(Dt); AnimateBody(Dt); return; }

	// health comes back 4 s after the last hit
	if (Now - LastHurt > 4.f && Health < MaxHealth) Health = FMath::Min(MaxHealth, Health + 28.f * Dt);

	const FLOWeapon& W = Weapons[Current];
	const APlayerController* Pc = Cast<APlayerController>(GetController());
	const float PadLX = Pc ? Pc->GetInputAnalogKeyState(EKeys::Gamepad_LeftX) : 0.f;
	const float PadLY = Pc ? Pc->GetInputAnalogKeyState(EKeys::Gamepad_LeftY) : 0.f;
	FVector2D Move((Down(EKeys::D) || Down(EKeys::Right) ? 1.f : 0.f) - (Down(EKeys::A) || Down(EKeys::Left) ? 1.f : 0.f) + PadLX,
		(Down(EKeys::W) || Down(EKeys::Up) ? 1.f : 0.f) - (Down(EKeys::S) || Down(EKeys::Down) ? 1.f : 0.f) + PadLY);
	if (Move.SizeSquared() > 1.f) Move.Normalize();

	const FLOAimPrefs& Prefs = FLOAimPrefs::Get();
	bool bFireHeld = Down(EKeys::LeftMouseButton) || (Pc && Pc->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis) > 0.4f);
	// a click shorter than one frame still counts, and one made just before the gun is ready is kept for a moment
	FireBuffer -= Dt;
	if (Pressed(EKeys::LeftMouseButton) || (bFireHeld && !bTriggerWas)) FireBuffer = FMath::Max(0.16f, Dt * 1.5f);
	bTriggerWas = bFireHeld;
	HostileTime = bOnHostile ? HostileTime + Dt : 0.f;
	if (Prefs.bAutoFire && HostileTime > 0.12f) { bFireHeld = true; if (!W.bAuto) FireBuffer = 0.1f; }

	const bool bAimKey = Down(EKeys::RightMouseButton) || (Pc && Pc->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis) > 0.4f);
	if (!Prefs.bToggleAds) bAdsOn = bAimKey;
	else if (Pressed(EKeys::RightMouseButton)) bAdsOn = !bAdsOn;
	if (Prefs.bToggleAds && (Pressed(EKeys::LeftShift) || Pressed(EKeys::RightShift))) bAdsOn = false;   // sprinting puts the sights down
	const bool bWantAim = bAdsOn && SwitchLeft <= 0.f && ReloadLeft <= 0.f;   // both hands are busy while reloading
	const bool bCrouchHeld = Down(EKeys::C) || Down(EKeys::LeftControl) || Down(EKeys::RightControl) || Down(EKeys::Gamepad_FaceButton_Right);
	const bool bSprintKey = Down(EKeys::LeftShift) || Down(EKeys::RightShift) || Down(EKeys::Gamepad_LeftThumbstick);
	const bool bWasSprinting = bSprintKey && Move.Y > 0.3f && !bWantAim && !bFireHeld && FireBuffer <= 0.f;
	UCharacterMovementComponent* M = GetCharacterMovement();

	// slide: press crouch while sprinting
	if (bCrouchHeld && !bCrouchWas && bWasSprinting && M->IsMovingOnGround() && SlideLeft <= 0.f)
	{
		SlideLeft = 0.75f;
		SlideDir = FRotator(0, Yaw, 0).Vector();
		AddTrauma(0.12f);
		LOSound::Play(this, "land", 0.8f, 0.6f);
	}
	bCrouchWas = bCrouchHeld;
	const bool bCrouch = bCrouchHeld || SlideLeft > 0.f;
	bSprinting = bWasSprinting && !bCrouch;
	Aim = FMath::FInterpConstantTo(Aim, bWantAim && !bSprinting ? 1.f : 0.f, Dt, 7.5f);
	if (bCrouch && !bIsCrouched) Crouch();
	if (!bCrouch && bIsCrouched) UnCrouch();

	// look: mouse movement is a distance (no Dt); zoomed look scales with the field-of-view ratio. Unreal's own mouse
	// smoothing and field-of-view scaling are switched off in DefaultInput.ini: they made the aim lag and slowed it twice.
	const float Fov = FMath::Lerp(HipFov, FMath::Lerp(W.AdsFov, 48.f, CamBlend), Aim);
	const float Ratio = FMath::Tan(FMath::DegreesToRadians(Fov) * 0.5f) / FMath::Tan(FMath::DegreesToRadians(HipFov) * 0.5f);
	const float Speeds = FMath::Lerp(FMath::Pow(1.2f, Prefs.Speed - 5.f), FMath::Pow(1.2f, Prefs.AdsSpeed - 5.f), Aim);   // blends while the sights come up
	float Mx = 0.f, My = 0.f;
	if (Pc)
	{
		Pc->GetInputMouseDelta(Mx, My);
		const float Rx = Pc->GetInputAnalogKeyState(EKeys::Gamepad_RightX), Ry = Pc->GetInputAnalogKeyState(EKeys::Gamepad_RightY);
		Mx += Rx * FMath::Abs(Rx) * 200.f * Dt / Sensitivity;   // squared: small stick movements stay small
		My += Ry * FMath::Abs(Ry) * 140.f * Dt / Sensitivity;
	}
	const float Scale = Sensitivity * Ratio * Speeds * AssistLook(Dt, bWantAim, bFireHeld || Aim > 0.3f || Move.SizeSquared() > 0.05f);
	MouseX = Mx * Scale; MouseY = My * Scale;
	Yaw += MouseX;
	float Dy = MouseY;
	if (Dy < 0.f && RecoilPitch > 0.f)
	{
		// pulling down cancels the climb first; otherwise the aim would end up in the ground once the recoil settles
		const float Take = FMath::Min(RecoilPitch, -Dy);
		RecoilPitch -= Take;
		Dy += Take;
	}
	Pitch = FMath::Clamp(Pitch + Dy, -85.f, 85.f);

	// movement
	float Speed = bSprinting ? 840.f : 520.f;
	if (Aim > 0.5f) Speed *= 0.6f;
	M->MaxWalkSpeed = Speed;
	M->MaxWalkSpeedCrouched = Aim > 0.5f ? 170.f : 280.f;
	M->MaxAcceleration = 4000.f;
	const FRotator YawRot(0, Yaw, 0);
	FVector Dir = YawRot.RotateVector(FVector(Move.Y, Move.X, 0.f));
	if (SlideLeft > 0.f)
	{
		SlideLeft -= Dt;
		Dir = SlideDir;
		M->MaxWalkSpeedCrouched = FMath::Lerp(300.f, 1200.f, FMath::Max(0.f, SlideLeft) / 0.75f);
		M->MaxAcceleration = 30000.f;
	}
	AddMovementInput(Dir, FMath::Min(1.f, Dir.Size()));
	if ((Pressed(EKeys::SpaceBar) || Pressed(EKeys::Gamepad_FaceButton_Bottom)) && M->IsMovingOnGround() && !bCrouch)
	{
		Jump();
		LOSound::Play(this, "jump", 1.f, 0.4f);
	}
	EyeZ = FMath::FInterpTo(EyeZ, bIsCrouched ? CrouchEye : StandEye, Dt, 12.f);
	const float Moving = Speed2D() / 100.f;   // m/s
	Bob += Moving * Dt * (bSprinting ? 1.5f : 1.9f);

	// weapon switching
	int32 Pick = -1;
	if (Pressed(EKeys::One)) Pick = 0;
	if (Pressed(EKeys::Two)) Pick = 1;
	if (Pressed(EKeys::Three)) Pick = 2;
	if (Pressed(EKeys::MouseScrollDown) || Pressed(EKeys::Gamepad_FaceButton_Top)) Pick = (Current + 1) % 3;
	if (Pressed(EKeys::MouseScrollUp)) Pick = (Current + 2) % 3;
	if (Pick >= 0 && Pick != Current)
	{
		Current = Pick; SwitchLeft = 0.45f; ReloadLeft = 0.f; ShotIndex = 0;
		ShowModel();
		bPumped = true; ReloadWas = 0.f;
		LOSound::Play(this, "cloth", 1.1f, 0.45f);
	}
	SwitchLeft -= Dt;

	// reload
	if (ReloadLeft > 0.f)
	{
		ReloadLeft -= Dt;
		if (ReloadLeft <= 0.f)
		{
			const int32 Take = FMath::Min(W.Mag - InMag[Current], Reserve[Current]);
			InMag[Current] += Take; Reserve[Current] -= Take;
		}
	}
	else if ((Pressed(EKeys::R) || Pressed(EKeys::Gamepad_FaceButton_Left) || InMag[Current] == 0) && InMag[Current] < W.Mag && Reserve[Current] > 0 && SwitchLeft <= 0.f)
	{
		ReloadLeft = W.Reload;
		ReloadWas = 0.f; bPumped = true;
		if (!bNewView || bThird) LOSound::Play(this, "reload", 1.f, 0.6f);
	}

	// spread grows with shots and movement, shrinks when still, crouched or aiming
	const float BaseSpread = FMath::Lerp(W.HipSpread, W.AdsSpread, Aim) * (1.f + Moving * 0.12f) * (bCrouch ? 0.7f : 1.f);
	Spread = FMath::Max(FMath::FInterpConstantTo(Spread, BaseSpread, Dt, 8.f), BaseSpread);

	// the camera moves first, so a shot goes where the crosshair is now and not where it was one frame ago
	ApplyView(Dt);
	FindTarget();

	// firing on a scheduled clock (several shots in one long frame, never banked)
	const bool bCan = !bSprinting && ReloadLeft <= 0.f && SwitchLeft <= 0.f;
	const float Interval = 1.f / W.Rate;
	if (bCan && (FireBuffer > 0.f || (bFireHeld && W.bAuto)))
	{
		if (NextShot < Now - Interval) NextShot = Now;
		int32 Guard = 0;
		while (NextShot <= Now && Guard++ < 4)
		{
			if (InMag[Current] <= 0) { LOSound::Play(this, "empty", 1.f, 0.6f); NextShot = Now + 0.25f; break; }
			FireBuffer = 0.f;
			Fire(W);
			NextShot += Interval;
			if (!W.bAuto || !bFireHeld) break;
		}
	}
	if (Now - LastShot > 0.4f) ShotIndex = 0;

	// hold G to see where the grenade will go, let go to throw it
	const bool bGrenadeHeld = Down(EKeys::G) || Down(EKeys::Gamepad_RightShoulder);
	if (bGrenadeReady && !bGrenadeHeld) { bGrenadeReady = false; ThrowGrenade(); }
	else if (!bGrenadeReady && (Pressed(EKeys::G) || Pressed(EKeys::Gamepad_RightShoulder)))
	{
		if (Grenades > 0) bGrenadeReady = bGrenadeHeld;
		if (Grenades > 0 && !bGrenadeHeld) ThrowGrenade();   // a tap shorter than one frame
	}

	if (Pressed(EKeys::V) || Pressed(EKeys::Gamepad_RightThumbstick))
	{
		SetThird(!bThird);
		LOStudents::SetThirdPerson(bThird);
	}

	AnimateBody(Dt);
}

// ------------------------------------------------------------------------------------------------ aiming help
void ALOPlayer::FindTarget()
{
	AimAt = nullptr;
	AimEdge = 99.f;
	bOnHostile = bBlocked = false;
	const FVector Eye = HeadPosition(), Cam = Camera->GetComponentLocation(), Fwd = Camera->GetForwardVector();
	FCollisionQueryParams Q(SCENE_QUERY_STAT(LOLook), false, this);

	// what the shot would hit
	const FVector Dir = AimDirection(Eye);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Dir * 25000.f, ECC_Visibility, Q))
	{
		ALOSoldier* S = Cast<ALOSoldier>(Hit.GetActor());
		if (S && S->IsAlive()) { bOnHostile = true; Focus = S; FocusLeft = 1.2f; }
		// over the shoulder the camera can see past a corner that the rifle cannot
		FHitResult See;
		const FVector Start = Cam + Fwd * FMath::Max(0.f, FVector::DotProduct(Eye - Cam, Fwd));
		const FVector End = GetWorld()->LineTraceSingleByChannel(See, Start, Start + Fwd * 25000.f, ECC_Visibility, Q) ? See.ImpactPoint : Start + Fwd * 25000.f;
		bBlocked = !bOnHostile && FVector::Dist(Eye, End) - Hit.Distance > 120.f;
		BlockPoint = Hit.ImpactPoint;
	}

	const ALOGameMode* GM = Game();
	if (!GM) return;
	float Best = 1e9f;
	const float Slope = Fwd.Z / FMath::Max(0.05f, Fwd.Size2D());
	for (ALOSoldier* S : GM->Soldiers)
	{
		if (!IsValid(S) || !S->IsAlive()) continue;
		const FVector Feet = S->GetActorLocation();
		const float Dist = FVector::Dist(Feet, Cam);
		if (Dist > 9000.f || Dist < 150.f) continue;
		// the point of his body nearest the crosshair, knees to head
		const FVector P(Feet.X, Feet.Y, FMath::Clamp(Cam.Z + Slope * FVector::Dist2D(Feet, Cam), Feet.Z + 55.f, Feet.Z + 170.f));
		const float Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Fwd, (P - Cam).GetSafeNormal()), -1.0, 1.0)));
		const float Edge = FMath::Max(0.f, Off - FMath::RadiansToDegrees(FMath::Atan(26.f / Dist)));
		const float Mark = Edge + Dist / 4000.f;
		if (Edge > 8.f || Mark >= Best) continue;
		if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, P, ECC_Visibility, Q) && Hit.GetActor() != S) continue;   // never through walls
		Best = Mark; AimAt = S; AimEdge = Edge; AimPoint = P;
	}
	if (AimAt.IsValid() && AimEdge < 1.f) { Focus = AimAt; FocusLeft = 1.2f; }
}

float ALOPlayer::AssistLook(float Dt, bool bWantAim, bool bEngaged)
{
	const float Help = FLOAimPrefs::Get().Assist * 0.5f;
	const bool bRaise = bWantAim && !bAimWas;
	bAimWas = bWantAim;
	ALOSoldier* T = AimAt.Get();
	if (!T || !T->IsAlive() || Help <= 0.f) { TrackWas = nullptr; SnapLeft = 0.f; return 1.f; }

	// friction: the mouse slows near an enemy
	const float Near = FMath::Clamp(1.f - AimEdge / FMath::Lerp(2.4f, 1.5f, Aim), 0.f, 1.f);

	// tracking: half of his movement (and of your own strafing) is followed for you, only while you are engaged
	const FRotator To = (T->GetActorLocation() + FVector(0, 0, 125.f) - HeadPosition()).Rotation();
	if (TrackWas.Get() == T && bEngaged)
	{
		Yaw += FMath::Clamp(FMath::FindDeltaAngleDegrees(TrackYaw, float(To.Yaw)), -4.f, 4.f) * 0.5f * Help * Near;
		Pitch += FMath::Clamp(FMath::FindDeltaAngleDegrees(TrackPitch, float(To.Pitch)), -3.f, 3.f) * 0.5f * Help * Near;
	}
	TrackWas = T; TrackYaw = To.Yaw; TrackPitch = To.Pitch;

	// snap: raising the sights close to an enemy brings them onto his chest in about a sixth of a second
	if (bRaise && AimEdge > 0.f && AimEdge < 6.f) SnapLeft = 0.16f;
	if (!bWantAim) SnapLeft = 0.f;
	if (SnapLeft > 0.f)
	{
		const FVector Chest(AimPoint.X, AimPoint.Y, FMath::Min(AimPoint.Z, T->GetActorLocation().Z + 140.0));
		const FRotator Need = (Chest - Camera->GetComponentLocation()).Rotation(), Is = Camera->GetComponentRotation();
		const float K = FMath::Min(1.f, Dt / SnapLeft) * Help;
		Yaw += FMath::FindDeltaAngleDegrees(float(Is.Yaw), float(Need.Yaw)) * K;
		Pitch += FMath::FindDeltaAngleDegrees(float(Is.Pitch), float(Need.Pitch)) * K;
		SnapLeft -= Dt;
	}
	return 1.f - 0.45f * Help * Near;
}

float ALOPlayer::ShotSpread() const
{
	const FLOWeapon& W = Weapons[Current];
	return W.Pellets > 1 ? FMath::Lerp(W.HipSpread, W.AdsSpread, Aim) : Spread;
}

float ALOPlayer::SpreadPixels(float ScreenWidth) const
{
	return FMath::Tan(FMath::DegreesToRadians(ShotSpread())) / FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView) * 0.5f) * ScreenWidth * 0.5f;
}

// ------------------------------------------------------------------------------------------------ motion
void ALOPlayer::TickMotion(float Dt)
{
	if (Dt <= 0.f) return;
	const FVector Vel = GetVelocity();
	Accel = FMath::VInterpTo(Accel, (Vel - VelWas) / Dt, Dt, 12.f);
	VelWas = Vel;
	TurnRate = FMath::FInterpTo(TurnRate, FMath::FindDeltaAngleDegrees(YawWas, Yaw) / Dt, Dt, 10.f);
	YawWas = Yaw;
	const FRotator Flat(0, Yaw, 0);
	const FVector La = Flat.UnrotateVector(Accel), Lv = Flat.UnrotateVector(Vel);

	// landing: a dip as deep as the fall was fast
	const bool bAir = GetCharacterMovement()->IsFalling();
	if (bAir) FallSpeed = FMath::Max(0.f, -Vel.Z);
	else if (bAirWas && FallSpeed > 150.f)
	{
		const float Hard = FMath::Clamp(FallSpeed / 900.f, 0.2f, 1.3f);
		LandS.Knock(-13.f * Hard, 2.6f);
		FlinchPitchS.Knock(-6.f * Hard, 4.f);
		LOSound::Play(this, "land", FMath::FRandRange(0.95f, 1.05f), 0.5f * Hard);
		FallSpeed = 0.f;
	}
	bAirWas = bAir;
	LandS.Step(0.f, Dt, 2.6f, 0.75f);

	// the body leans into speeding up, stopping and fast turns
	LeanFwdS.Step(FMath::Clamp(La.X / 4000.f, -1.f, 1.f) * 7.f + (bSprinting ? 6.f : 0.f), Dt, 2.4f, 0.7f);
	LeanSideS.Step(FMath::Clamp(La.Y / 4000.f, -1.f, 1.f) * 6.f + FMath::Clamp(TurnRate * float(Lv.X) / 40000.f, -1.f, 1.f) * 7.f, Dt, 2.4f, 0.7f);
	// the camera is left behind a little when setting off and catches up; hardly at all while aiming
	const float Loose = 1.f - Aim * 0.85f;
	LagFwdS.Step(-Lv.X * 0.030f * Loose, Dt, 1.6f, 1.f);
	LagSideS.Step(-Lv.Y * 0.018f * Loose, Dt, 1.6f, 1.f);
	KickS.Step(0.f, Dt, 5.f, 0.55f);
	FlinchPitchS.Step(0.f, Dt, 4.f, 0.5f);
	FlinchYawS.Step(0.f, Dt, 4.f, 0.5f);
	FlinchRollS.Step(0.f, Dt, 4.f, 0.5f);
	// the first-person gun trails behind the mouse
	SwayYawS.Step(FMath::Clamp(-MouseX / Dt * 0.02f, -6.f, 6.f) * Loose, Dt, 3.f, 0.65f);
	SwayPitchS.Step(FMath::Clamp(-MouseY / Dt * 0.02f, -5.f, 5.f) * Loose, Dt, 3.f, 0.65f);
	GunRollS.Step(0.f, Dt, 5.f, 0.5f);
	const float Firm = Current == 0 ? 6.5f : Current == 1 ? 3.6f : 5.f;   // a heavy kick takes longer to come back
	GunBackS.Step(0.f, Dt, Firm, 0.65f);
	GunUpS.Step(0.f, Dt, Firm, 0.6f);
	GunSideS.Step(0.f, Dt, Firm, 0.6f);
	MouseX = MouseY = 0.f;
	SprintBlend = FMath::FInterpTo(SprintBlend, bSprinting ? 1.f : 0.f, Dt, 7.f);
}

FVector ALOPlayer::SpreadDir(const FVector& Dir, float Rad) const
{
	if (Rad <= 0.f) return Dir;
	const float R = Rad * FMath::Sqrt(FMath::FRand()), Th = FMath::FRand() * 2.f * PI;
	const FVector Right = Camera->GetRightVector(), Up = Camera->GetUpVector();
	return (Dir + Right * FMath::Tan(R) * FMath::Cos(Th) + Up * FMath::Tan(R) * FMath::Sin(Th)).GetSafeNormal();
}

void ALOPlayer::Fire(const FLOWeapon& W)
{
	InMag[Current]--;
	ShotsFired++;
	LastShot = GetWorld()->GetTimeSeconds();
	LOSound::Play(this, W.Sound, FMath::FRandRange(0.95f, 1.05f), 0.8f);
	bool bAnyHit = false, bHead = false, bKill = false;
	ALOSoldier* HitSoldier = nullptr;
	const FVector Start = HeadPosition();
	FVector Straight = AimDirection(Start);
	const float Help = FLOAimPrefs::Get().Assist * 0.5f;
	// bullet magnetism: a shot that would only just miss goes to the body instead
	if (!bOnHostile && AimAt.IsValid() && AimAt->IsAlive() && AimEdge < FMath::Lerp(1.1f, 0.7f, Aim) * Help) Straight = (AimPoint - Start).GetSafeNormal();
	const bool bHelped = Help > 0.f && W.Pellets == 1 && AimEdge < 1.1f;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(LOShot), false, this);
	for (int32 p = 0; p < W.Pellets; p++)
	{
		const float Rad = FMath::DegreesToRadians(ShotSpread() * (bHelped ? 1.f - 0.4f * Help : 1.f));
		const FVector Dir = SpreadDir(Straight, Rad);
		FVector End = Start + Dir * 25000.f;
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Q))
		{
			End = Hit.ImpactPoint;
			ALOSoldier* S = Cast<ALOSoldier>(Hit.GetActor());
			UPrimitiveComponent* C = Hit.GetComponent();
			if (S && S->IsAlive() && C)
			{
				const bool bH = C->ComponentHasTag(TEXT("LOHead"));
				const float Mult = bH ? W.HeadMult : C->ComponentHasTag(TEXT("LOLegs")) ? 0.75f : 1.f;
				const float D = Hit.Distance;
				const float Fall = D <= W.Near ? 1.f : D >= W.Far ? W.MinFalloff : FMath::Lerp(1.f, W.MinFalloff, (D - W.Near) / (W.Far - W.Near));
				bAnyHit = true; bHead |= bH; HitSoldier = S;
				LOVfx::Hit(GetWorld(), Hit.ImpactPoint, Dir);
				if (S->ApplyDamage(W.Damage * Fall * Mult, GetActorLocation())) bKill = true;
			}
			else Sparks(Hit.ImpactPoint, Hit.ImpactNormal);
		}
		if (p == 0 && GunTip()) ALOFx::Tracer(GetWorld(), GunTip()->GetComponentLocation() + Straight * 20.f, End, FLinearColor(1.f, 0.8f, 0.45f), 1.6f, 0.05f);
	}
	// a spent casing flies out to the right (the shotgun's comes out on the pump)
	if (GunTip() && bThird) LOVfx::Muzzle(GetWorld(), GunTip()->GetComponentLocation(), Straight);
	else if (GunTip() && Aim < 0.5f) LOVfx::MuzzleView(GetWorld(), GunTip()->GetComponentLocation(), Straight, ViewScale * ViewK);
	const FVector Port = bThird && GunTip() ? GunTip()->GetComponentLocation() - Straight * Weapons[Current].ModelLength * 0.6f
		: Camera->GetComponentLocation() + Camera->GetForwardVector() * 30.f + Camera->GetRightVector() * 12.f - Camera->GetUpVector() * 10.f;
	LOVfx::Casing(GetWorld(), Port,
		Camera->GetRightVector(), Camera->GetUpVector(), GetVelocity());
	if (bAnyHit)
	{
		ShotsHit++;
		LOSound::Play(this, "hit", bHead ? 1.4f : 1.f, 0.7f);
		if (ALOGameMode* G = Game()) G->OnSoldierHit(HitSoldier, bHead, bKill);
	}

	// recoil: an offset that decays, with a learnable pattern (up, then alternating sideways)
	// the first shots kick less, so short bursts are easy to hold
	RecoilPitch += W.RecoilPitch * (1.f - Aim * 0.35f) * (W.Pellets > 1 ? 1.f : FMath::Lerp(0.55f, 1.f, FMath::Min(1.f, ShotIndex / 6.f)));
	KickS.Knock(W.Pellets > 1 ? 9.f : Current == 2 ? 5.f : 2.6f, 5.f);
	GunRollS.Knock(FMath::FRandRange(-2.5f, 2.5f) * (1.f - Aim * 0.6f), 5.f);
	{
		const float Hard = 1.f - Aim * 0.35f, Tip = 1.f - Aim * 0.8f;   // aimed, the gun comes straight back and the sight stays on the target
		GunBackS.Knock((Current == 0 ? 1.9f : Current == 1 ? 6.5f : 2.4f) * Hard, Current == 0 ? 6.5f : Current == 1 ? 3.6f : 5.f);
		GunUpS.Knock((Current == 0 ? 0.9f : Current == 1 ? 8.f : 6.f) * Tip, Current == 0 ? 6.5f : Current == 1 ? 3.6f : 5.f);
		GunSideS.Knock((Current == 0 ? 0.7f : 1.5f) * FMath::FRandRange(-1.f, 1.f) * Tip, 5.f);
	}
	if (Current == 1) { bPumped = false; ReloadWas = 0.f; }
	RecoilYaw += W.RecoilYaw * (ShotIndex % 4 < 2 ? 1.f : -1.f) * (ShotIndex > 2 ? 1.f : 0.3f);
	ShotIndex++;
	Spread = FMath::Min(W.MaxSpread, Spread + W.SpreadPerShot);
	AddTrauma(W.Pellets > 1 ? 0.22f : 0.06f);
	FlashLeft = 0.05f;
}

void ALOPlayer::Sparks(const FVector& At, const FVector& Nrm)
{
	LOSound::PlayAt(this, "impact", At, 0.5f);
	LOVfx::Impact(GetWorld(), At, Nrm);
}

bool ALOPlayer::LookPoint(float Range, FVector& Out) const
{
	const FVector Eye = HeadPosition();
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(LOPoint), false, this);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + AimDirection(Eye) * Range, ECC_Visibility, Q)) return false;
	Out = Hit.ImpactPoint;
	return true;
}

FVector ALOPlayer::GrenadeVelocity() const
{
	return Camera->GetForwardVector() * 1700.f + FVector(0, 0, 400.f) + GetVelocity() * 0.5f;
}

void ALOPlayer::GrenadeArc(TArray<FVector>& Out) const
{
	Out.Reset();
	FVector P = HeadPosition() + Camera->GetForwardVector() * 60.f, V = GrenadeVelocity();
	Out.Add(P);
	const FVector Gravity(0, 0, GetWorld()->GetGravityZ());
	FCollisionQueryParams Q(SCENE_QUERY_STAT(LOArc), false, this);
	for (int32 i = 0; i < 48; i++)   // up to the first bounce; where it rolls after that is up to the player to learn
	{
		const float Dt = 0.05f;
		const FVector N = P + V * Dt + Gravity * (0.5f * Dt * Dt);
		V += Gravity * Dt;
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, P, N, ECC_Visibility, Q)) { Out.Add(Hit.ImpactPoint); return; }
		Out.Add(N);
		P = N;
	}
}

void ALOPlayer::ThrowGrenade()
{
	Grenades--;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector From = HeadPosition() + Camera->GetForwardVector() * 60.f;
	ALOGrenade* G = GetWorld()->SpawnActor<ALOGrenade>(From, FRotator::ZeroRotator, P);
	if (!G) return;
	TWeakObjectPtr<ALOPlayer> Self(this);
	G->OnExplode = [Self](const FVector& At) { if (Self.IsValid()) Self->Explode(At); };
	G->Throw(this, GrenadeVelocity());
	LOSound::Play(this, "whoosh", 1.3f, 0.5f);
}

void ALOPlayer::Explode(const FVector& At)
{
	LOSound::PlayAt(this, "boom", At, 1.f);
	LOVfx::Explosion(GetWorld(), At);
	constexpr float Radius = 800.f;
	if (ALOGameMode* GM = Game())
	{
		for (ALOSoldier* S : GM->Soldiers)
		{
			if (!IsValid(S) || !S->IsAlive()) continue;
			const float D = FVector::Dist(At, S->GetActorLocation() + FVector(0, 0, 100));
			if (D > Radius) continue;
			const bool bKilled = S->ApplyDamage(FMath::Lerp(160.f, 20.f, D / Radius), At);
			GM->OnSoldierHit(S, false, bKilled);
		}
	}
	const float Pd = FVector::Dist(At, GetActorLocation());
	if (Pd < Radius) ApplyHit(FMath::Lerp(90.f, 10.f, Pd / Radius), At);
	AddTrauma(FMath::Lerp(0.9f, 0.2f, FMath::Clamp(Pd / 4000.f, 0.f, 1.f)));
}

void ALOPlayer::ApplyView(float Dt)
{
	const float Now = GetWorld()->GetTimeSeconds();
	RecoilPitch = FMath::FInterpConstantTo(RecoilPitch, 0.f, Dt, Now - LastShot > 0.12f ? 14.f : 3.f);
	RecoilYaw = FMath::FInterpConstantTo(RecoilYaw, 0.f, Dt, 10.f);
	Trauma = FMath::Max(0.f, Trauma - Dt * 1.6f);
	ShakeT = FMath::Fmod(ShakeT + Dt * 13.f, 4096.f);
	const float Shake = Trauma * Trauma;
	// smooth noise instead of sine waves: random, but never a jump
	const float Sp = FMath::PerlinNoise1D(ShakeT) * 3.2f * Shake, Sy = FMath::PerlinNoise1D(ShakeT + 100.f) * 3.2f * Shake;
	const float Tilt = FMath::Clamp(float(FRotator(0, Yaw, 0).UnrotateVector(GetVelocity()).Y) / 520.f, -1.f, 1.f) * 0.9f * (1.f - Aim * 0.7f);
	const float Sr = FMath::PerlinNoise1D(ShakeT + 200.f) * 4.5f * Shake + (IsAlive() ? Tilt + StepRoll * 0.45f : 0.f);
	SetActorRotation(FRotator(0, Yaw + RecoilYaw, 0));
	if (AController* C = GetController()) C->SetControlRotation(FRotator(Pitch, Yaw, 0));
	// over the right shoulder in third person; the camera slides in when a wall is behind
	const FVector Eye(0, 0, EyeZ + LandS.X + StepBob * 2.6f);
	CamBlend = Dt > 0.f ? FMath::FInterpConstantTo(CamBlend, bThird ? 1.f : 0.f, Dt, 6.f) : (bThird ? 1.f : 0.f);
	FVector CamAt = Eye;
	if (CamBlend > 0.f)
	{
		const float Back = IsAlive() ? FMath::Lerp(255.f, 125.f, Aim) : 330.f;
		const FVector Want = FRotator(Pitch, 0, 0).RotateVector(FVector(-Back + LagFwdS.X, FMath::Lerp(58.f, 46.f, Aim) + LagSideS.X, 14.f)) + (IsAlive() ? FVector::ZeroVector : FVector(0, 0, 40.f));
		const FVector From = HeadPosition(), Dir = GetActorRotation().RotateVector(Want);
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(LOCam), false, this);
		const bool bWall = GetWorld()->SweepSingleByObjectType(Hit, From, From + Dir, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(14.f), Q);
		const float Free = bWall ? FMath::Max(0.15f, Hit.Time) : 1.f;
		CamDist = Dt > 0.f && Free > CamDist ? FMath::FInterpTo(CamDist, Free, Dt, 6.f) : Free;   // in at once, out gently
		CamAt += Want * CamDist * FMath::SmoothStep(0.f, 1.f, CamBlend);
	}
	Camera->SetRelativeLocation(CamAt);
	Camera->SetRelativeRotation(FRotator(Pitch + RecoilPitch + Sp + LandS.X * 0.09f, Sy, Sr));
	const FLOWeapon& W = Weapons[Current];
	const float Vertical = FMath::Lerp(HipFov, FMath::Lerp(W.AdsFov, 48.f, CamBlend), Aim) + SprintBlend * 5.f;
	Camera->SetFieldOfView(HorizontalFov(Vertical));

	// view model
	if (!ViewRoot || !ViewPivot) return;
	ViewK = FMath::Tan(FMath::DegreesToRadians(Vertical * 0.5f)) / FMath::Tan(FMath::DegreesToRadians(ViewFov * 0.5f));
	ViewRoot->SetRelativeScale3D(FVector(ViewScale, ViewScale * ViewK, ViewScale * ViewK));

	const float Up = FMath::SmoothStep(0.f, 1.f, Aim), Loose = 1.f - Up * 0.88f;
	FVector Pos = FMath::Lerp(HipPos(Current), AdsPos(Current), Up);
	FRotator Rot = FMath::Lerp(FRotator(Current == 2 ? 1.f : 1.5f, -2.f, 0.f), FRotator::ZeroRotator, Up);
	Pos.Z -= FMath::Sin(Up * PI) * 1.2f;                                                     // the sights come up in a small arc
	Rot.Roll -= FMath::Sin(Up * PI) * 4.f;
	// breathing, always there; steps, on the same clock as the legs
	Pos += FVector(0.f, FMath::Sin(Now * 0.9f) * 0.10f, FMath::Sin(Now * 1.8f) * 0.16f) * (0.25f + 0.75f * Loose);
	Pos += FVector(0.f, StepRoll * 1.7f, StepBob * 1.5f) * (1.f - SprintBlend * 0.2f);
	Rot += FRotator(StepBob * 1.2f, StepRoll * 1.4f, StepRoll * 2.f);
	// running: the gun is carried across the chest
	const float Run = FMath::SmoothStep(0.f, 1.f, SprintBlend);
	Pos += (Current == 2 ? FVector(-3.f, -1.f, -5.f) : FVector(-4.f, -1.f, -5.f)) * Run;
	Rot += (Current == 2 ? FRotator(-22.f, -14.f, -6.f) : FRotator(-6.f, -34.f, -16.f)) * Run;
	// changing weapons: the new one comes up from below
	const float Low = FMath::Square(FMath::Clamp(SwitchLeft / 0.45f, 0.f, 1.f));
	Pos += FVector(-3.f, 3.f, -24.f) * Low;
	Rot += FRotator(-30.f, 12.f, 18.f) * Low;
	if (GetCharacterMovement()->IsFalling()) Pos.Z += FMath::Clamp(float(GetVelocity().Z) * -0.0022f, -1.6f, 1.6f) * Loose;
	// kick, sway behind the mouse, landings
	Pos += FVector(-GunBackS.X, SwayYawS.X * 0.35f, SwayPitchS.X * 0.35f - LandS.X * 0.22f * Loose + GunUpS.X * 0.06f);
	Rot += FRotator(GunUpS.X + SwayPitchS.X * 0.8f, SwayYawS.X * 0.8f + GunSideS.X, GunRollS.X + SwayYawS.X * 0.9f);
	PoseHands(Pos, Rot);
	ViewPivot->SetRelativeLocationAndRotation(Pos, Rot);
}
