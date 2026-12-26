// Legon Ops - the player, a student with a rifle, in third or first person (V): walk, sprint, crouch, slide and jump; mouse look with aim-down-sights
// scaling; three weapons written as data (rifle, shotgun, pistol); hitscan shots from the camera with disc spread;
// fire timing on a scheduled clock; recoil as a decaying offset; reloads; grenades; health that comes back
// after 4 seconds; and camera shake from decaying trauma.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "LOMotion.h"
#include "LOPlayer.generated.h"

class UCameraComponent;
class UPointLightComponent;
class UStaticMeshComponent;
class ALOSoldier;
class ALOGameMode;
class USkeletalMeshComponent;

/** What the player chose under Controls > Aim settings; remembered between games */
struct FLOAimPrefs
{
	int32 Speed = 5, AdsSpeed = 5;   // 1..10
	int32 Assist = 2;                // 0 off, 1 light, 2 full
	bool bToggleAds = false, bAutoFire = false, bBlur = true;
	static FLOAimPrefs& Get();
	void Save() const;
};

struct FLOWeapon
{
	const TCHAR* Name;
	float Damage, HeadMult, Rate, Near, Far, MinFalloff;
	int32 Pellets, Mag, Reserve;
	float Reload, HipSpread, AdsSpread, SpreadPerShot, MaxSpread;
	float RecoilPitch, RecoilYaw, AdsFov;   // AdsFov is vertical, like HipFov
	bool bAuto;
	const TCHAR* Sound;
	const TCHAR* Model;
	float ModelLength;                       // cm, full size
};

UCLASS()
class LEGONOPS_API ALOPlayer : public ACharacter
{
	GENERATED_BODY()

public:
	ALOPlayer();
	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;

	static const FLOWeapon Weapons[3];
	static constexpr float HipFov = 62.f;       // vertical degrees (about 95 horizontal at 16:9)
	static constexpr float MaxHealth = 100.f;

	void Spawn(const FVector& Feet, float Yaw);
	void ApplyHit(float Damage, const FVector& From);
	void AddAmmo(int32 Fraction);
	void Heal(float Amount) { if (Health > 0.f) Health = FMath::Min(MaxHealth, Health + Amount); }
	void AddTrauma(float T) { Trauma = FMath::Min(1.f, Trauma + T); }
	void Explode(const FVector& At);

	/** Where a grenade thrown now would fly (for the arc on the HUD while G is held) */
	void GrenadeArc(TArray<FVector>& Out) const;
	/** The point under the crosshair, within Range cm */
	bool LookPoint(float Range, FVector& Out) const;

	bool bControl = false;
	bool bThird = true;          // over-the-shoulder camera
	bool bOnHostile = false;     // the crosshair is on an enemy
	bool bGrenadeReady = false;  // G is held
	bool bBlocked = false;       // something close stops the bullet before the point under the crosshair
	FVector BlockPoint = FVector::ZeroVector;
	TWeakObjectPtr<ALOSoldier> Focus;   // the enemy last aimed at: the HUD shows its health
	float FocusLeft = 0.f;
	/** Half the width of the circle the next shot lands in, in pixels */
	float SpreadPixels(float ScreenWidth) const;
	float LastHurt = -99.f;
	float Health = MaxHealth;
	bool IsAlive() const { return Health > 0.f; }
	int32 Current = 0, Grenades = 3, ShotsFired = 0, ShotsHit = 0;
	int32 InMag[3] = { 0, 0, 0 }, Reserve[3] = { 0, 0, 0 };
	float Spread = 1.f, Aim = 0.f, Yaw = 0.f;
	/** The rifle has a red dot sight: the HUD draws its dot */
	bool HasRedDot() const { return bNewView && Current == 0 && !bThird; }
	bool IsReloading() const { return ReloadLeft > 0.f; }
	float ReloadFraction() const { return 1.f - FMath::Clamp(ReloadLeft / Weapons[Current].Reload, 0.f, 1.f); }
	FVector HeadPosition() const;
	FVector FeetPosition() const;
	float Speed2D() const;
	bool IsCrouchedNow() const { return bIsCrouched || SlideLeft > 0.f; }

private:
	UPROPERTY() TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<USceneComponent> ViewRoot;
	/** Carries the gun and both hands: everything that moves in first person. ViewRoot only sets the scale of the view */
	UPROPERTY() TObjectPtr<USceneComponent> ViewPivot;
	UPROPERTY() TObjectPtr<USceneComponent> Models[3];
	UPROPERTY() TObjectPtr<USceneComponent> LeftArm[3];
	UPROPERTY() TObjectPtr<USceneComponent> Mover[3];    // rifle: magazine, shotgun: pump, pistol: slide
	UPROPERTY() TObjectPtr<USceneComponent> PistolMag;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Shell;      // the round in the fingers while the shotgun is loaded
	UPROPERTY() TObjectPtr<UStaticMeshComponent> ShellBase;
	UPROPERTY() TObjectPtr<UPointLightComponent> ViewLight;
	UPROPERTY() TObjectPtr<USceneComponent> Muzzles[3];
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Flash;
	UPROPERTY() TObjectPtr<UPointLightComponent> FlashLight;

	/** The student's body, seen in third person and as a shadow in first person */
	UPROPERTY() TObjectPtr<USceneComponent> BodyRoot;
	UPROPERTY() TObjectPtr<USkeletalMeshComponent> Body;
	UPROPERTY() TObjectPtr<USceneComponent> BodyGuns[3];
	UPROPERTY() TObjectPtr<USceneComponent> BodyMuzzles[3];
	int32 Student = 0;
	float CamBlend = 1.f, CamDist = 0.f, DeadTime = 0.f;
	void AnimateBody(float Dt);
	void SetThird(bool bOn);
	USceneComponent* GunTip() const { return bThird && BodyMuzzles[Current] ? BodyMuzzles[Current].Get() : Muzzles[Current].Get(); }
	FVector GrenadeVelocity() const;
	/** Where the camera is looking, seen from the eye: in third person the two are not in the same place */
	FVector AimDirection(const FVector& From) const;

	// aiming help: the enemy nearest the crosshair, and how far off it the crosshair is
	TWeakObjectPtr<ALOSoldier> AimAt, TrackWas;
	FVector AimPoint = FVector::ZeroVector;
	float AimEdge = 99.f, TrackYaw = 0.f, TrackPitch = 0.f, SnapLeft = 0.f, FireBuffer = 0.f, HostileTime = 0.f;
	bool bAimWas = false, bAdsOn = false;
	void FindTarget();
	/** Slows the mouse over an enemy, moves with him, and pulls onto him when the sights come up. Returns the mouse scale */
	float AssistLook(float Dt, bool bWantAim, bool bEngaged);
	float ShotSpread() const;

	// motion
	FLOSpring KickS, FlinchPitchS, FlinchYawS, FlinchRollS, LeanFwdS, LeanSideS, LandS, LagFwdS, LagSideS, SwayYawS, SwayPitchS, GunRollS;
	FVector VelWas = FVector::ZeroVector, Accel = FVector::ZeroVector;
	float AimPitchNow = 0.f, BodyYaw = 0.f, YawWas = 0.f, TurnRate = 0.f, FallSpeed = 0.f, SprintBlend = 0.f, StepWas = -1.f, StepBob = 0.f, StepRoll = 0.f, MouseX = 0.f, MouseY = 0.f;
	bool bTurning = false, bAirWas = false;
	void TickMotion(float Dt);

	// the gun's own springs: pushed back, tipped up, turned aside
	FLOSpring GunBackS, GunUpS, GunSideS;
	float ViewK = 1.f, ReloadWas = 0.f;
	bool bNewView = false, bPumped = true;
	void PoseHands(FVector& Pos, FRotator& Rot);
	float SightZ[3] = { 14.9f, 6.9f, 8.35f };
	float Pitch = 0.f, RecoilPitch = 0.f, RecoilYaw = 0.f, NextShot = 0.f, LastShot = -9.f, ReloadLeft = 0.f, SwitchLeft = 0.f;
	float Trauma = 0.f, ShakeT = 0.f, Bob = 0.f, FlashLeft = 0.f, SlideLeft = 0.f, EyeZ = 72.f;
	int32 ShotIndex = 0;
	bool bTriggerWas = false, bCrouchWas = false, bSprinting = false;
	FVector SlideDir = FVector::ForwardVector;
	bool bBuilt = false;

	void BuildView();
	void BuildModel(int32 i);
	void ShowModel();
	void Fire(const FLOWeapon& W);
	FVector SpreadDir(const FVector& Dir, float Rad) const;
	void Sparks(const FVector& At, const FVector& Normal);
	void ThrowGrenade();
	void ApplyView(float Dt);
	ALOGameMode* Game() const;
	float HorizontalFov(float VerticalDeg) const;
	FVector HipPos(int32 i) const;
	FVector AdsPos(int32 i) const;

	// input (read straight from the player controller each frame)
	bool Down(const FKey& K) const;
	bool Pressed(const FKey& K) const;
};
