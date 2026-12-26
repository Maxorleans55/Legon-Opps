#include "LOFx.h"
#include "LOCommon.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DecalComponent.h"
#include "Kismet/GameplayStatics.h"

ALOFx::ALOFx()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
}

ALOFx* ALOFx::Emit(UWorld* World, const FLOFxDesc& D)
{
	if (!World) return nullptr;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ALOFx* Fx = World->SpawnActor<ALOFx>(D.Where, D.Rot, P);
	if (!Fx) return nullptr;
	Fx->Desc = D;
	if (Fx->Desc.EndSize.Z < 0.f)   // X alone may be negative: a mirrored picture
		 Fx->Desc.EndSize = D.Size;
	Fx->Desc.Life = FMath::Max(0.01f, D.Life);
	Fx->Velocity = D.Velocity;
	const bool bFlip = D.Look == ELOLook::Flip || D.Look == ELOLook::FlipAdd;
	UStaticMesh* Quad = bFlip ? Cast<UStaticMesh>(LO::FxAsset(TEXT("LegonQuad"))) : nullptr;
	Fx->Mesh->SetStaticMesh(Quad ? Quad : D.bSphere || bFlip ? LO::Sphere() : LO::Cube());
	Fx->Mesh->SetRelativeScale3D(D.Size / 100.f);
	Fx->Mesh->SetCastShadow(D.bShadow);

	UMaterialInterface* Base = D.Look == ELOLook::Glow ? LO::GlowBase() : D.Look == ELOLook::Smoke ? LO::SmokeBase() : nullptr;
	if (Quad) Base = Cast<UMaterialInterface>(LO::FxAsset(D.Look == ELOLook::Flip ? TEXT("M_LOFlip") : TEXT("M_LOFlipAdd")));
	else if (bFlip) Base = D.Look == ELOLook::Flip ? LO::SmokeBase() : LO::GlowBase();   // not imported yet: the old soft shapes
	if (Base)
	{
		Fx->Mid = UMaterialInstanceDynamic::Create(Base, Fx);
		Fx->Mid->SetVectorParameterValue(TEXT("Color"), D.Color);
		Fx->Mid->SetScalarParameterValue(TEXT("Intensity"), D.Intensity);
		Fx->Mid->SetScalarParameterValue(TEXT("Opacity"), D.Delay > 0.f ? 0.f : D.Opacity);
		if (Quad)
		{
			const TCHAR* Names[4] = { TEXT("T_LOFlipBoom"), TEXT("T_LOFlipPuff"), TEXT("T_LOMuzzleFront"), TEXT("T_LOMuzzleSide") };
			Fx->Mid->SetTextureParameterValue(TEXT("Tex"), Cast<UTexture>(LO::FxAsset(Names[int32(D.Pic)])));
			Fx->Mid->SetScalarParameterValue(TEXT("Grid"), D.Pic == ELOPic::Boom || D.Pic == ELOPic::Puff ? 8.f : 2.f);
			Fx->Mid->SetScalarParameterValue(TEXT("Frame"), D.FrameFrom);
			Fx->Mid->SetScalarParameterValue(TEXT("Soft"), FMath::Clamp(FMath::Abs(Fx->Desc.EndSize.Z) * 0.10f, 1.5f, 60.f));   // soft edge where it meets a surface, in cm
			Fx->FaceCamera();
		}
		Fx->Mesh->SetMaterial(0, Fx->Mid);
	}
	else Fx->Mesh->SetMaterial(0, LO::Mat(D.Color));   // effect materials not made yet: plain colour

	Fx->Age = -D.Delay;
	Fx->SetActorHiddenInGame(D.Delay > 0.f);
	if (D.LightCandela > 0.f)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(Fx);
		L->SetupAttachment(Fx->Root);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(D.LightCandela);
		L->SetAttenuationRadius(D.LightRadius);
		L->SetLightColor(D.LightColor);
		L->SetCastShadows(false);
		L->RegisterComponent();
		Fx->Light = L;
		Fx->LightStart = D.LightCandela;
	}
	return Fx;
}

ALOFx* ALOFx::Spawn(UWorld* World, bool bSphere, const FLinearColor& Color, const FVector& Where, const FRotator& Rot,
	const FVector& SizeCm, float Life, const FVector& Vel, float Gravity, bool bShrink, float LightCandela, float LightRadius, bool bGrow)
{
	FLOFxDesc D;
	D.bSphere = bSphere; D.Color = Color; D.Where = Where; D.Rot = Rot; D.Life = Life; D.Velocity = Vel; D.Gravity = Gravity;
	D.Size = bGrow ? SizeCm * 0.3f : SizeCm;
	D.EndSize = bShrink ? SizeCm * 0.05f : SizeCm;
	D.LightCandela = LightCandela; D.LightRadius = LightRadius;
	return Emit(World, D);
}

void ALOFx::Tracer(UWorld* World, const FVector& A, const FVector& B, const FLinearColor& Color, float WidthCm, float Life)
{
	const FVector Dv = B - A;
	const float Len = Dv.Size();
	if (Len < 1.f) return;
	FLOFxDesc D;
	D.bSphere = false;
	D.Look = ELOLook::Glow;
	D.Color = Color;
	D.Intensity = 12.f;
	D.Where = (A + B) * 0.5f;
	D.Rot = Dv.Rotation();
	D.Size = FVector(Len, WidthCm, WidthCm);
	D.EndSize = FVector(Len, WidthCm * 0.3f, WidthCm * 0.3f);
	D.Life = Life;
	Emit(World, D);
}

// The picture's face (+Y) turns to the camera, its top (+Z) stays up on the screen
void ALOFx::FaceCamera()
{
	const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!Cam) return;
	const FVector To = (Cam->GetCameraLocation() - GetActorLocation()).GetSafeNormal();
	if (To.IsNearlyZero()) return;
	FQuat Q;
	if (!Desc.Axis.IsNearlyZero())
	{
		// lies along the barrel and turns about it to show its side
		const FVector X = Desc.Axis.GetSafeNormal();
		FVector Y = To - X * FVector::DotProduct(To, X);
		if (!Y.Normalize()) return;
		Q = FRotationMatrix::MakeFromXY(X, Y).ToQuat();
	}
	else Q = FQuat(To, FMath::DegreesToRadians(Desc.Spin)) * FRotationMatrix::MakeFromYZ(To, Cam->GetActorUpVector()).ToQuat();
	SetActorRotation(Q);
	// a big flat picture would be sliced by the wall or the ground behind it: draw it nearer the camera, and smaller to match
	const float Big = FMath::Abs(Desc.EndSize.Z);
	if (Big > 100.f && Desc.Axis.IsNearlyZero())
	{
		const float Dist = FVector::Dist(Cam->GetCameraLocation(), GetActorLocation());
		const float Shift = FMath::Min(Big * 0.42f, Dist * 0.5f);
		Nearer = (Dist - Shift) / FMath::Max(1.f, Dist);
		Mesh->SetRelativeLocation(FVector(0.f, Shift, 0.f));
	}
}

void ALOFx::Tick(float Dt)
{
	Super::Tick(Dt);
	Age += Dt;
	if (Age < 0.f) return;
	if (IsHidden()) SetActorHiddenInGame(false);
	const float K = FMath::Clamp(Age / Desc.Life, 0.f, 1.f);
	if (!Velocity.IsZero() || Desc.Gravity != 0.f)
	{
		Velocity.Z -= Desc.Gravity * Dt;
		if (Desc.Drag > 0.f) Velocity *= FMath::Max(0.f, 1.f - Desc.Drag * Dt);
		SetActorLocation(GetActorLocation() + Velocity * Dt);
	}
	if (Desc.bStreak && !Velocity.IsNearlyZero()) SetActorRotation(Velocity.Rotation());
	// size eases out (fast at first, then settles), brightness or opacity fades
	const float E = 1.f - FMath::Square(1.f - K);
	Mesh->SetRelativeScale3D(FMath::Lerp(Desc.Size, Desc.EndSize, E) * Nearer / 100.f);
	if (Mid && (Desc.Look == ELOLook::Flip || Desc.Look == ELOLook::FlipAdd))
	{
		FaceCamera();
		// fast at the start, slower as it cools; the flipbook fades itself out at the end
		const float Play = Desc.Look == ELOLook::Flip ? FMath::Pow(K, 0.78f) : 0.f;
		Mid->SetScalarParameterValue(TEXT("Frame"), FMath::Lerp(Desc.FrameFrom, Desc.FrameTo, Play));
		Mid->SetScalarParameterValue(TEXT("Opacity"), Desc.Opacity * (Desc.Look == ELOLook::Flip ? FMath::Min(1.f, (1.f - K) * 3.f) : 1.f - K * K));
	}
	else if (Mid)
	{
		if (Desc.Look == ELOLook::Glow) Mid->SetScalarParameterValue(TEXT("Opacity"), Desc.Opacity * FMath::Pow(1.f - K, 1.5f));
		else Mid->SetScalarParameterValue(TEXT("Opacity"), Desc.Opacity * (1.f - K) * FMath::Min(1.f, K * 8.f + 0.3f));
	}
	if (Light) Light->SetIntensity(LightStart * FMath::Square(1.f - K));
	if (Age >= Desc.Life) Destroy();
}

// ------------------------------------------------------------------------------------------------ effects
namespace LOVfx
{
	static const FLinearColor Fire(1.f, 0.55f, 0.18f);
	static const FLinearColor Spark(1.f, 0.72f, 0.32f);

	/** A puff of simulated dust or smoke */
	static void Dust(UWorld* W, const FVector& At, const FVector& Vel, const FLinearColor& Col, float From, float To, float Life, float Opacity, float Delay = 0.f, float FirstFrame = 2.f)
	{
		FLOFxDesc D;
		D.Look = ELOLook::Flip; D.Pic = ELOPic::Puff; D.Color = Col; D.Intensity = 0.f; D.Opacity = Opacity;
		D.Where = At; D.Velocity = Vel; D.Drag = 3.2f; D.Spin = FMath::FRand() * 360.f;
		D.Size = FVector(From * 1.9f); D.EndSize = FVector(To * 1.9f);   // the puff fills only the middle of its picture
		D.Life = Life; D.FrameFrom = FirstFrame; D.Delay = Delay;
		ALOFx::Emit(W, D);
	}

	static void SparkBurst(UWorld* W, const FVector& At, const FVector& Dir, float Cone, int32 Count, float Slow, float Fast, float Life, float Length)
	{
		for (int32 i = 0; i < Count; i++)
		{
			FLOFxDesc S;
			S.Look = ELOLook::Glow; S.Color = Spark; S.Intensity = 30.f; S.bSphere = false; S.bStreak = true;
			const FVector V = (Dir + FMath::VRand() * Cone).GetSafeNormal() * FMath::FRandRange(Slow, Fast);
			S.Where = At; S.Rot = V.Rotation(); S.Velocity = V; S.Gravity = 980.f; S.Drag = 1.2f;
			S.Size = FVector(Length * FMath::FRandRange(0.7f, 1.4f), 0.7f, 0.7f); S.EndSize = FVector(Length * 0.3f, 0.35f, 0.35f);
			S.Life = Life * FMath::FRandRange(0.5f, 1.2f);
			ALOFx::Emit(W, S);
		}
	}

	void Muzzle(UWorld* W, const FVector& At, const FVector& Dir)
	{
		// three layers: a flame from the side, a star facing the camera, and a wisp of smoke that stays behind
		FLOFxDesc F;
		F.Look = ELOLook::FlipAdd; F.Pic = ELOPic::MuzzleSide; F.FrameFrom = F.FrameTo = float(FMath::RandRange(0, 3)); F.Intensity = 8.f;
		const float L = FMath::FRandRange(48.f, 70.f);
		F.Axis = Dir; F.Where = At + Dir * L * 0.46f;
		F.Size = FVector(L, L, L * 0.62f); F.EndSize = F.Size * 1.15f; F.Life = 0.07f;   // two frames on a slow laptop, or it is missed
		F.LightCandela = 45.f; F.LightRadius = 800.f;
		ALOFx::Emit(W, F);
		FLOFxDesc S = F;
		S.Pic = ELOPic::MuzzleFront; S.Axis = FVector::ZeroVector; S.Where = At + Dir * 3.f; S.Spin = FMath::FRand() * 360.f;
		S.Size = FVector(FMath::FRandRange(24.f, 34.f)); S.EndSize = S.Size * 0.8f; S.Life = 0.06f; S.LightCandela = 0.f; S.Intensity = 5.f;
		ALOFx::Emit(W, S);
		if (FMath::FRand() < 0.6f)
			Dust(W, At + Dir * 14.f, Dir * 110.f + FVector(0, 0, 25.f), FLinearColor(0.42f, 0.42f, 0.44f), 12.f, 52.f, 0.8f, 0.20f, 0.03f, 6.f);
	}

	void MuzzleView(UWorld* W, const FVector& At, const FVector& Dir, float Scale)
	{
		FLOFxDesc S;
		S.Look = ELOLook::FlipAdd; S.Pic = ELOPic::MuzzleFront; S.FrameFrom = S.FrameTo = float(FMath::RandRange(0, 3)); S.Intensity = 3.f;
		S.Where = At + Dir * 3.f * Scale; S.Spin = FMath::FRand() * 360.f;
		S.Size = FVector(FMath::FRandRange(20.f, 28.f) * Scale); S.EndSize = S.Size * 0.8f; S.Life = 0.045f;
		ALOFx::Emit(W, S);
		if (FMath::FRand() < 0.4f) Dust(W, At + Dir * 10.f * Scale, Dir * 60.f * Scale + FVector(0, 0, 14.f * Scale), FLinearColor(0.42f, 0.42f, 0.44f), 9.f * Scale, 34.f * Scale, 0.6f, 0.14f, 0.03f, 6.f);
	}

	void Mark(UWorld* W, const FVector& At, const FVector& N, bool bScorch)
	{
		UMaterialInterface* Base = Cast<UMaterialInterface>(LO::FxAsset(TEXT("M_LODecal")));
		if (!W || !Base) return;
		// the picture is thrown along the decal's X axis, onto the surface, turned at random
		FRotator Rot = (-N).Rotation();
		Rot.Roll = FMath::FRand() * 360.f;
		const float R = bScorch ? 210.f : FMath::FRandRange(6.5f, 9.f);
		UDecalComponent* D = UGameplayStatics::SpawnDecalAtLocation(W, Base, FVector(bScorch ? 90.f : 9.f, R, R), At, Rot, bScorch ? 40.f : 25.f);
		if (!D) return;
		if (bScorch)
			if (UMaterialInstanceDynamic* M = D->CreateDynamicMaterialInstance()) M->SetTextureParameterValue(TEXT("Tex"), Cast<UTexture>(LO::FxAsset(TEXT("T_LODecalScorch"))));
		D->SetFadeScreenSize(0.002f);
		D->SetFadeOut(bScorch ? 30.f : 20.f, bScorch ? 10.f : 5.f, false);
	}

	void Impact(UWorld* W, const FVector& At, const FVector& N)
	{
		const bool bGround = N.Z > 0.7f;
		if (bGround)
		{
			// earth: a brown spurt straight up, clods, hardly a spark
			const FLinearColor Earth(0.20f, 0.145f, 0.085f);
			Dust(W, At + N * 10.f, N * 260.f + FMath::VRand() * 30.f, Earth, 14.f, 78.f, 0.75f, 0.85f);
			Dust(W, At + N * 4.f, FMath::VRand() * 40.f + N * 40.f, FLinearColor(0.34f, 0.28f, 0.20f), 20.f, 95.f, 1.4f, 0.42f, 0.05f, 8.f);
		}
		else
		{
			// plaster: pale dust thrown back off the wall, sparks, and a hole that stays
			Dust(W, At + N * 7.f, N * 190.f + FVector(0, 0, 20.f), FLinearColor(0.60f, 0.57f, 0.51f), 9.f, 60.f, 0.6f, 0.85f);
			Dust(W, At + N * 10.f, N * 55.f + FVector(0, 0, -25.f), FLinearColor(0.66f, 0.63f, 0.57f), 16.f, 85.f, 1.6f, 0.38f, 0.06f, 8.f);
			SparkBurst(W, At, N, 0.9f, 5, 300.f, 900.f, 0.22f, 9.f);
			Mark(W, At, N, false);
		}
		for (int32 i = 0; i < 4; i++)   // chips or clods
		{
			FLOFxDesc C;
			C.bSphere = false; C.Color = bGround ? FLinearColor(0.10f, 0.07f, 0.04f) : FLinearColor(0.52f, 0.50f, 0.45f);
			C.Where = At + N * 2.f; C.Velocity = (N * 1.2f + FMath::VRand() * 0.8f) * FMath::FRandRange(140.f, 360.f); C.Gravity = 980.f;
			C.Rot = FRotator(FMath::FRand() * 360.f, FMath::FRand() * 360.f, 0.f);
			C.Size = FVector(FMath::FRandRange(0.8f, 2.2f), FMath::FRandRange(0.8f, 1.8f), 0.8f); C.Life = 0.7f;
			ALOFx::Emit(W, C);
		}
	}

	void Hit(UWorld* W, const FVector& At, const FVector& Dir)
	{
		// fabric dust, no gore
		Dust(W, At, Dir * 150.f, FLinearColor(0.30f, 0.30f, 0.22f), 9.f, 46.f, 0.45f, 0.75f);
	}

	void Casing(UWorld* W, const FVector& From, const FVector& Right, const FVector& Up, const FVector& BaseVel)
	{
		FLOFxDesc C;
		C.bSphere = false; C.Color = FLinearColor(0.85f, 0.6f, 0.2f);
		C.Where = From;
		C.Velocity = BaseVel + Right * FMath::FRandRange(180.f, 260.f) + Up * FMath::FRandRange(120.f, 200.f);
		C.Gravity = 980.f;
		C.Rot = FRotator(FMath::FRand() * 360.f, FMath::FRand() * 360.f, FMath::FRand() * 360.f);
		C.Size = FVector(2.4f, 0.9f, 0.9f);
		C.Life = 0.9f;
		ALOFx::Emit(W, C);
	}

	// Timing is what sells it: 0.00 s light and flash, 0.02 s fireball, sparks and earth, 0.1 s dust racing out over the
	// ground, 0.5 s the fire turns to soot, and the smoke hangs for seconds
	void Explosion(UWorld* W, const FVector& Where)
	{
		if (!W) return;
		// next to a wall the fire goes the other way: start the picture out in the open
		FVector At = Where;
		for (int32 i = 0; i < 8; i++)
		{
			const FVector Dir(FMath::Cos(i * PI / 4.f), FMath::Sin(i * PI / 4.f), 0.f);
			FHitResult Wall;
			if (W->LineTraceSingleByObjectType(Wall, Where + FVector(0, 0, 60.f), Where + FVector(0, 0, 60.f) + Dir * 320.f, FCollisionObjectQueryParams(ECC_WorldStatic)))
				At -= Dir * (320.f - Wall.Distance) * 0.5f;
		}
		FLOFxDesc Flash;
		Flash.Look = ELOLook::FlipAdd; Flash.Pic = ELOPic::MuzzleFront; Flash.FrameFrom = Flash.FrameTo = float(FMath::RandRange(0, 3)); Flash.Intensity = 16.f;
		Flash.Where = At + FVector(0, 0, 60.f); Flash.Size = FVector(520.f); Flash.EndSize = FVector(760.f); Flash.Life = 0.09f;
		ALOFx::Emit(W, Flash);

		FLOFxDesc Ball;   // two simulated fireballs, one late, smaller and mirrored, so no two blasts look alike
		Ball.Look = ELOLook::Flip; Ball.Pic = ELOPic::Boom; Ball.Color = FLinearColor(0.10f, 0.092f, 0.085f); Ball.Intensity = 9.f;
		const float S = FMath::FRandRange(720.f, 860.f);
		Ball.Where = At + FVector(0, 0, S * 0.30f); Ball.Size = FVector(S * 0.80f); Ball.EndSize = FVector(S * 1.25f);
		Ball.Velocity = FVector(0, 0, 60.f); Ball.Life = 2.3f; Ball.Delay = 0.02f;
		Ball.LightCandela = 700.f; Ball.LightRadius = 2600.f;
		ALOFx::Emit(W, Ball);
		FLOFxDesc Second = Ball;
		const float Side = FMath::FRand() * 2.f * PI;
		Second.Where = At + FVector(FMath::Cos(Side) * 90.f, FMath::Sin(Side) * 90.f, S * 0.18f);
		Second.Size = FVector(-S * 0.45f, S * 0.45f, S * 0.45f); Second.EndSize = FVector(-S * 0.80f, S * 0.80f, S * 0.80f);
		Second.Life = 1.7f; Second.Delay = 0.07f; Second.LightCandela = 0.f; Second.Spin = FMath::FRandRange(-25.f, 25.f);
		ALOFx::Emit(W, Second);

		for (int32 i = 0; i < 9; i++)   // dust racing outwards along the ground
		{
			const float A = (i + FMath::FRand() * 0.7f) * 2.f * PI / 9.f;
			const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f);
			Dust(W, At + Out * 60.f + FVector(0, 0, 28.f), Out * FMath::FRandRange(900.f, 1500.f) + FVector(0, 0, 60.f), FLinearColor(0.36f, 0.30f, 0.22f), 90.f, 380.f, FMath::FRandRange(1.6f, 2.6f), 0.55f, 0.03f);
		}
		for (int32 i = 0; i < 3; i++)   // smoke that hangs and drifts
			Dust(W, At + FVector(FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(-90.f, 90.f), 170.f + i * 110.f), FVector(120.f, 60.f, 240.f + i * 60.f), FLinearColor(0.13f, 0.125f, 0.12f), 260.f, 760.f + i * 90.f, 5.5f + i, 0.55f, 0.55f + i * 0.15f, 5.f);
		for (int32 i = 0; i < 5; i++)   // earth thrown up in fingers
		{
			const FVector V = (FVector(0, 0, 1.1f) + FMath::VRand() * 0.75f).GetSafeNormal() * FMath::FRandRange(700.f, 1300.f);
			Dust(W, At + FVector(0, 0, 40.f), V, FLinearColor(0.12f, 0.09f, 0.06f), 45.f, 190.f, FMath::FRandRange(0.7f, 1.1f), 0.9f);
		}
		SparkBurst(W, At + FVector(0, 0, 30.f), FVector(0, 0, 0.7f), 1.2f, 20, 700.f, 2300.f, 0.75f, 26.f);
		for (int32 i = 0; i < 14; i++)   // clods
		{
			FLOFxDesc D;
			D.bSphere = false; D.Color = FLinearColor(0.06f, 0.045f, 0.03f);
			D.Where = At + FVector(0, 0, 30.f);
			D.Velocity = (FMath::VRand() + FVector(0, 0, 1.2f)).GetSafeNormal() * FMath::FRandRange(500.f, 1300.f); D.Gravity = 980.f;
			D.Rot = FRotator(FMath::FRand() * 360.f, FMath::FRand() * 360.f, 0.f);
			D.Size = FVector(FMath::FRandRange(3.f, 9.f), FMath::FRandRange(3.f, 7.f), FMath::FRandRange(2.f, 5.f)); D.Life = 1.6f;
			ALOFx::Emit(W, D);
		}
		// the scorched patch, on whatever ground is below
		FHitResult Hit;
		if (W && W->LineTraceSingleByObjectType(Hit, At + FVector(0, 0, 60.f), At - FVector(0, 0, 250.f), FCollisionObjectQueryParams(ECC_WorldStatic)))
			Mark(W, Hit.ImpactPoint, Hit.ImpactNormal, true);
	}
}

// ------------------------------------------------------------------------------------------------ grenade
ALOGrenade::ALOGrenade()
{
	PrimaryActorTick.bCanEverTick = true;
	Ball = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Ball"));
	SetRootComponent(Ball);
	Ball->SetRelativeScale3D(FVector(0.24f));
	Ball->SetCollisionProfileName(TEXT("PhysicsActor"));
}

void ALOGrenade::Throw(AActor* Thrower, const FVector& Velocity)
{
	// the mesh is set here, not in the constructor, so nothing is loaded while the class default is built
	Ball->SetStaticMesh(LO::Sphere());
	Ball->SetMaterial(0, LO::Mat(FLinearColor(0.05f, 0.08f, 0.03f)));
	Ball->SetSimulatePhysics(true);
	Ball->SetMassOverrideInKg(NAME_None, 0.4f);
	if (Thrower) Ball->IgnoreActorWhenMoving(Thrower, true);
	Ball->SetPhysicsLinearVelocity(Velocity);
	Ball->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * 500.f);
}

void ALOGrenade::Tick(float Dt)
{
	Super::Tick(Dt);
	Fuse -= Dt;
	TrailT -= Dt;
	if (TrailT <= 0.f && Fuse > 0.f)   // a faint fuse trail so the throw can be followed
	{
		TrailT = 0.05f;
		LOVfx::Dust(GetWorld(), GetActorLocation(), FVector(0, 0, 15.f), FLinearColor(0.55f, 0.55f, 0.56f), 7.f, 26.f, 0.6f, 0.30f);
	}
	if (Fuse <= 0.f)
	{
		const FVector At = GetActorLocation();
		if (OnExplode) OnExplode(At);
		Destroy();
	}
}
