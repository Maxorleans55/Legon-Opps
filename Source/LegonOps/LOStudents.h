// Legon Ops - the playable students: who they are, their Blender models (/Game/LegonOps/Students), and the
// animation that lets the legs run while the upper body aims, reloads or holds the pistol.
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "LOStudents.generated.h"

class UAnimSequence;
class USceneComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;

struct FLOStudentInfo
{
	const TCHAR* Name;
	const TCHAR* Outfit;
	FLinearColor Skin;     // linear, for the first-person hands
	FLinearColor Sleeve;   // the skin colour again for short sleeves
};

enum class ELOClip : uint8 { Idle, Walk, Strafe, Run, Crouch, CrouchWalk, Jump, Death, Reload, Pistol, PistolReload, Count, None = 255 };

/** Two clips cross-fading into each other */
struct FLOClipBlend
{
	ELOClip Now = ELOClip::None, Before = ELOClip::None;
	float TimeNow = 0.f, TimeBefore = 0.f, Alpha = 1.f;
};

UCLASS(Transient, NotBlueprintable)
class LEGONOPS_API ULOStudentAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequence>> Clips;   // by ELOClip

	// set by the owner every frame
	ELOClip Lower = ELOClip::Idle;
	ELOClip Upper = ELOClip::None;   // None: the whole body follows Lower
	float Rate = 1.f;                // playback speed of Lower (negative walks backwards)
	float UpperFraction = -1.f;      // 0..1 places the upper clip (reloads); below 0 it loops
	float AimPitch = 0.f;            // degrees, up is positive
	float AimYaw = 0.f;              // the chest turned away from the hips, right is positive
	float AimRoll = 0.f;             // the chest leaning sideways (flinches), right is positive

	/** 0..1 through the present step cycle, or -1 when not walking: the camera and the footsteps follow it */
	float StepPhase() const;

	// read by the proxy
	FLOClipBlend LowerBlend, UpperBlend;
	float UpperWeight = 0.f;

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

private:
	void Step(FLOClipBlend& B, ELOClip Want, float Dt, float Speed, float FadeSeconds);
	float Length(ELOClip C) const;
};

namespace LOStudents
{
	const TArray<FLOStudentInfo>& All();
	/** The student chosen in the menu, and first or third person; both are remembered */
	int32 Selected();
	void Select(int32 Index);
	bool ThirdPerson();
	void SetThirdPerson(bool bOn);

	/** The student's body under Parent, facing +X, standing on Parent's origin. Null if the models are not imported yet. */
	USkeletalMeshComponent* Build(AActor* Owner, USceneComponent* Parent, int32 Student);
	/** Hangs one of the player's weapons on the gun bone. OutMuzzle sits at the barrel tip. */
	USceneComponent* AttachGun(AActor* Owner, USkeletalMeshComponent* Body, int32 Weapon, USceneComponent*& OutMuzzle);
	/** First-person arms for a weapon, in the weapon's own space. Null if they are not imported yet. */
	/** A piece of the first-person view (/Game/LegonOps/View, from make_viewmodel.py): an arm, a weapon, a magazine. Null if missing. */
	UStaticMeshComponent* ViewPart(AActor* Owner, USceneComponent* Parent, const FString& Name);
	UStaticMeshComponent* AttachArms(AActor* Owner, USceneComponent* GunRoot, int32 Weapon, int32 Student);
}
