// Legon Ops - visual effects and the thrown grenade.
//
// Fire, smoke and dust are flat pictures that face the camera and play a simulated flipbook (Tools/Art/fire_sim.c);
// sparks and tracers are thin glowing streaks; bullet holes and scorch marks are decals. Each one grows, moves,
// falls and fades on its own clock, and an effect is several of them layered with different timing. LOVfx builds the game's effects from them:
// muzzle flashes, tracers, impact sparks and dust, shell casings, hit puffs and explosions. If the materials
// have not been made yet, the same effects are drawn with plain colours.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LOFx.generated.h"

class UStaticMeshComponent;
class UPointLightComponent;
class UMaterialInstanceDynamic;

enum class ELOLook : uint8 { Solid, Glow, Smoke, Flip, FlipAdd };
enum class ELOPic : uint8 { Boom, Puff, MuzzleFront, MuzzleSide };

struct FLOFxDesc
{
	bool bSphere = true;
	ELOLook Look = ELOLook::Solid;
	FLinearColor Color = FLinearColor::White;
	float Intensity = 1.f;          // glow brightness (or smoke tint brightness)
	float Opacity = 1.f;            // starting opacity (smoke) / strength (glow)
	FVector Where = FVector::ZeroVector;
	FRotator Rot = FRotator::ZeroRotator;
	FVector Size = FVector(10.f);   // cm
	FVector EndSize = FVector(-1.f);// cm at the end of life (negative: same as Size)
	float Life = 0.2f;
	FVector Velocity = FVector::ZeroVector;
	float Gravity = 0.f;            // cm/s2
	float Drag = 0.f;               // 1/s
	float LightCandela = 0.f, LightRadius = 0.f;
	FLinearColor LightColor = FLinearColor(1.f, 0.65f, 0.35f);
	bool bShadow = false;
	// Flip and FlipAdd: which pictures, from which frame to which, turned how much
	ELOPic Pic = ELOPic::Puff;
	float FrameFrom = 0.f, FrameTo = 63.f;
	float Spin = 0.f;               // degrees, about the view direction
	FVector Axis = FVector::ZeroVector;   // set: the picture's left-to-right follows this direction (side flames)
	float Delay = 0.f;              // seconds before it appears
	bool bStreak = false;           // Glow: turns and stretches along its own speed
};

UCLASS()
class LEGONOPS_API ALOFx : public AActor
{
	GENERATED_BODY()
public:
	ALOFx();
	virtual void Tick(float DeltaSeconds) override;

	static ALOFx* Emit(UWorld* World, const FLOFxDesc& D);

	/** Old simple form (solid colour shape), kept for callers that want plain shapes */
	static ALOFx* Spawn(UWorld* World, bool bSphere, const FLinearColor& Color, const FVector& Where, const FRotator& Rot,
		const FVector& SizeCm, float Life, const FVector& Velocity = FVector::ZeroVector, float Gravity = 0.f,
		bool bShrink = false, float LightCandela = 0.f, float LightRadius = 0.f, bool bGrow = false);

	/** A thin glowing streak from A to B */
	static void Tracer(UWorld* World, const FVector& A, const FVector& B, const FLinearColor& Color, float WidthCm, float Life);

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<UPointLightComponent> Light;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Mid;
	FLOFxDesc Desc;
	float Age = 0.f, LightStart = 0.f;
	void FaceCamera();
	float Nearer = 1.f;   // scale that hides the shift towards the camera
	FVector Velocity = FVector::ZeroVector;
};

namespace LOVfx
{
	/** Muzzle flash in the world (enemy rifles); the player's own flash lives on the view model */
	void Muzzle(UWorld* W, const FVector& At, const FVector& Dir);
	/** The same flame for the first-person gun, which is drawn at Scale of its real size */
	void MuzzleView(UWorld* W, const FVector& At, const FVector& Dir, float Scale);
	/** Bullet hitting a wall or the ground: sparks, a dust puff and a fleck of debris */
	void Impact(UWorld* W, const FVector& At, const FVector& Normal);
	/** The mark left behind: a bullet hole on walls, a scorch on the ground */
	void Mark(UWorld* W, const FVector& At, const FVector& Normal, bool bScorch);
	/** Bullet hitting a soldier: a small puff of fabric dust (no gore) */
	void Hit(UWorld* W, const FVector& At, const FVector& Dir);
	/** A spent brass casing thrown out of the ejection port */
	void Casing(UWorld* W, const FVector& From, const FVector& Right, const FVector& Up, const FVector& BaseVelocity);
	/** Grenade: flash, fireball, shockwave ring, debris and a rising smoke column */
	void Explosion(UWorld* W, const FVector& At);
}

UCLASS()
class LEGONOPS_API ALOGrenade : public AActor
{
	GENERATED_BODY()
public:
	ALOGrenade();
	virtual void Tick(float DeltaSeconds) override;
	void Throw(AActor* Thrower, const FVector& Velocity);

	TFunction<void(const FVector&)> OnExplode;

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Ball;
	float Fuse = 2.4f;
	float TrailT = 0.f;
};
