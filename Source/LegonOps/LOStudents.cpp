#include "LOStudents.h"
#include "LOCommon.h"
#include "LOGunModel.h"
#include "LOPlayer.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "AnimationRuntime.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Misc/ConfigCacheIni.h"

// ------------------------------------------------------------------------------------------------ animation
namespace
{
	const TCHAR* ClipNames[int32(ELOClip::Count)] = { TEXT("Idle"), TEXT("Walk"), TEXT("Strafe"), TEXT("Run"), TEXT("Crouch"),
		TEXT("CrouchWalk"), TEXT("Jump"), TEXT("Death"), TEXT("Reload"), TEXT("Pistol"), TEXT("PistolReload") };

	bool Gait(ELOClip C) { return C == ELOClip::Walk || C == ELOClip::Strafe || C == ELOClip::Run || C == ELOClip::CrouchWalk; }
}

struct FLOStudentProxy : public FAnimInstanceProxy
{
	explicit FLOStudentProxy(UAnimInstance* In) : FAnimInstanceProxy(In) {}

	const UAnimSequence* Clips[int32(ELOClip::Count)] = {};
	FLOClipBlend Lower, Upper;
	float UpperWeight = 0.f, AimPitch = 0.f, AimYaw = 0.f, AimRoll = 0.f;

	virtual void PreUpdate(UAnimInstance* In, float Dt) override
	{
		FAnimInstanceProxy::PreUpdate(In, Dt);
		const ULOStudentAnim* A = CastChecked<ULOStudentAnim>(In);
		for (int32 i = 0; i < int32(ELOClip::Count); i++) Clips[i] = A->Clips.IsValidIndex(i) ? A->Clips[i].Get() : nullptr;
		Lower = A->LowerBlend;
		Upper = A->UpperBlend;
		UpperWeight = A->UpperWeight;
		AimPitch = A->AimPitch;
		AimYaw = A->AimYaw;
		AimRoll = A->AimRoll;
	}

	bool Sample(ELOClip C, float Time, FPoseContext& Out) const
	{
		const UAnimSequence* S = C < ELOClip::Count ? Clips[int32(C)] : nullptr;
		if (!S) return false;
		FAnimationPoseData Data(Out);
		S->GetAnimationPose(Data, FAnimExtractContext(double(Time), false));
		return true;
	}

	bool SampleBlend(const FLOClipBlend& B, FPoseContext& Out)
	{
		if (!Sample(B.Now, B.TimeNow, Out)) return false;
		if (B.Alpha < 0.999f)
		{
			FPoseContext Old(this);
			if (Sample(B.Before, B.TimeBefore, Old))
				for (const FCompactPoseBoneIndex I : Out.Pose.ForEachBoneIndex())
				{
					FTransform T = Old.Pose[I];
					T.BlendWith(Out.Pose[I], B.Alpha);
					Out.Pose[I] = T;
				}
		}
		return true;
	}

	virtual bool Evaluate(FPoseContext& Output) override
	{
		if (!SampleBlend(Lower, Output)) { Output.ResetToRefPose(); return true; }

		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const int32 MeshSpine = Bones.GetPoseBoneIndexForBoneName(TEXT("spine"));
		if (MeshSpine == INDEX_NONE) return true;
		const FCompactPoseBoneIndex Spine = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshSpine));
		if (!Spine.IsValid()) return true;

		if (UpperWeight > 0.001f)
		{
			FPoseContext Up(this);
			if (SampleBlend(Upper, Up))
			{
				// parents come before children, so one pass marks everything from the spine up
				TArray<bool, TInlineAllocator<64>> bUpper;
				bUpper.Init(false, Output.Pose.GetNumBones());
				for (const FCompactPoseBoneIndex I : Output.Pose.ForEachBoneIndex())
				{
					const FCompactPoseBoneIndex P = Bones.GetParentBoneIndex(I);
					bUpper[I.GetInt()] = I == Spine || (P.IsValid() && bUpper[P.GetInt()]);
					if (bUpper[I.GetInt()]) Output.Pose[I].BlendWith(Up.Pose[I], UpperWeight);
				}
			}
		}

		// aim by turning the spine: up and down, away from the hips, and leaning (the rifle hangs from the spine too)
		if (FMath::Abs(AimPitch) + FMath::Abs(AimYaw) + FMath::Abs(AimRoll) > 0.05f)
		{
			FQuat Parent = FQuat::Identity;
			for (FCompactPoseBoneIndex P = Bones.GetParentBoneIndex(Spine); P.IsValid(); P = Bones.GetParentBoneIndex(P))
				Parent = Output.Pose[P].GetRotation() * Parent;
			// the model faces +Y with -X on its right
			const FQuat Turn = FQuat(FVector(0, 0, 1), FMath::DegreesToRadians(AimYaw)) * FQuat(FVector(1, 0, 0), FMath::DegreesToRadians(AimPitch))
				* FQuat(FVector(0, 1, 0), FMath::DegreesToRadians(-AimRoll));
			FTransform& T = Output.Pose[Spine];
			T.SetRotation((Parent.Inverse() * Turn * Parent * T.GetRotation()).GetNormalized());
		}
		return true;
	}
};

FAnimInstanceProxy* ULOStudentAnim::CreateAnimInstanceProxy() { return new FLOStudentProxy(this); }
void ULOStudentAnim::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) { delete InProxy; }

float ULOStudentAnim::Length(ELOClip C) const
{
	const UAnimSequence* S = Clips.IsValidIndex(int32(C)) ? Clips[int32(C)].Get() : nullptr;
	return S ? FMath::Max(0.01f, S->GetPlayLength()) : 1.f;
}

void ULOStudentAnim::Step(FLOClipBlend& B, ELOClip Want, float Dt, float Speed, float FadeSeconds)
{
	if (Want != B.Now)
	{
		B.Before = B.Now;
		B.TimeBefore = B.TimeNow;
		// going from one gait to another keeps the same foot forward
		const float Phase = Gait(Want) && Gait(B.Before) ? B.TimeBefore / Length(B.Before) : 0.f;
		B.Now = Want;
		B.TimeNow = Phase * Length(Want);
		B.Alpha = B.Before == ELOClip::None ? 1.f : 0.f;
	}
	const float L = Length(B.Now);
	if (B.Now == ELOClip::Death) B.TimeNow = FMath::Min(L, B.TimeNow + Dt);
	else
	{
		B.TimeNow = FMath::Fmod(B.TimeNow + Dt * Speed, L);
		if (B.TimeNow < 0.f) B.TimeNow += L;
	}
	B.Alpha = FMath::Min(1.f, B.Alpha + Dt / FadeSeconds);
}

float ULOStudentAnim::StepPhase() const
{
	return Gait(LowerBlend.Now) ? LowerBlend.TimeNow / Length(LowerBlend.Now) : -1.f;
}

void ULOStudentAnim::NativeUpdateAnimation(float Dt)
{
	Super::NativeUpdateAnimation(Dt);
	Step(LowerBlend, Lower, Dt, Rate, Lower == ELOClip::Death ? 0.1f : 0.16f);
	if (Upper != ELOClip::None)
	{
		Step(UpperBlend, Upper, Dt, 1.f, 0.14f);
		if (UpperFraction >= 0.f) UpperBlend.TimeNow = FMath::Clamp(UpperFraction, 0.f, 1.f) * Length(Upper);
	}
	UpperWeight = FMath::FInterpConstantTo(UpperWeight, Upper != ELOClip::None ? 1.f : 0.f, Dt, 7.f);
}

// ------------------------------------------------------------------------------------------------ students
namespace LOStudents
{
	const TArray<FLOStudentInfo>& All()
	{
		static const FLinearColor S1(0.115f, 0.050f, 0.026f), S2(0.170f, 0.075f, 0.038f), S3(0.075f, 0.032f, 0.018f), S4(0.135f, 0.060f, 0.030f);
		static const TArray<FLOStudentInfo> A = {
			{ TEXT("Student 1"), TEXT("Navy T-shirt with gold trim"), S1, S1 },
			{ TEXT("Student 2"), TEXT("Gold hoodie with navy trim"), S2, FLinearColor(0.64f, 0.34f, 0.035f) },
			{ TEXT("Student 3"), TEXT("White shirt and navy tie"), S3, FLinearColor(0.68f, 0.69f, 0.70f) },
			{ TEXT("Student 4"), TEXT("Navy T-shirt with white trim"), S4, S4 },
		};
		return A;
	}

	int32 Selected()
	{
		int32 V = 0;
		GConfig->GetInt(TEXT("LegonOps"), TEXT("Student"), V, GGameUserSettingsIni);
		return FMath::Clamp(V, 0, All().Num() - 1);
	}

	void Select(int32 Index)
	{
		GConfig->SetInt(TEXT("LegonOps"), TEXT("Student"), FMath::Clamp(Index, 0, All().Num() - 1), GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	bool ThirdPerson()
	{
		bool b = true;
		GConfig->GetBool(TEXT("LegonOps"), TEXT("ThirdPerson"), b, GGameUserSettingsIni);
		return b;
	}

	void SetThirdPerson(bool bOn)
	{
		GConfig->SetBool(TEXT("LegonOps"), TEXT("ThirdPerson"), bOn, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	static TArray<FAssetData> Assets(const FString& Folder)
	{
		TArray<FAssetData> Found;
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssetsByPath(FName(*Folder), Found, true);
		return Found;
	}

	USkeletalMeshComponent* Build(AActor* Owner, USceneComponent* Parent, int32 Student)
	{
		// found by type and name, so the exact asset names the importer picks do not matter
		USkeletalMesh* Mesh = nullptr;
		TArray<TObjectPtr<UAnimSequence>> Clips;
		Clips.SetNum(int32(ELOClip::Count));
		for (const FAssetData& A : Assets(FString::Printf(TEXT("/Game/LegonOps/Students/S%d"), Student + 1)))
		{
			if (A.AssetClassPath == USkeletalMesh::StaticClass()->GetClassPathName()) Mesh = Cast<USkeletalMesh>(A.GetAsset());
			else if (A.AssetClassPath == UAnimSequence::StaticClass()->GetClassPathName())
				for (int32 i = 0; i < int32(ELOClip::Count); i++)
					if (A.AssetName.ToString().EndsWith(FString(TEXT("_")) + ClipNames[i])) Clips[i] = Cast<UAnimSequence>(A.GetAsset());
		}
		if (!Mesh || !Clips[0]) return nullptr;

		USkeletalMeshComponent* C = NewObject<USkeletalMeshComponent>(Owner);
		C->SetupAttachment(Parent);
		C->SetSkeletalMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));   // the model faces +Y
		C->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		C->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		C->SetAnimInstanceClass(ULOStudentAnim::StaticClass());
		C->RegisterComponent();
		Owner->AddInstanceComponent(C);
		if (ULOStudentAnim* Anim = Cast<ULOStudentAnim>(C->GetAnimInstance())) Anim->Clips = MoveTemp(Clips);
		return C;
	}

	USceneComponent* AttachGun(AActor* Owner, USkeletalMeshComponent* Body, int32 Weapon, USceneComponent*& OutMuzzle)
	{
		OutMuzzle = nullptr;
		if (!Body || !Body->GetSkeletalMeshAsset()) return nullptr;
		const FReferenceSkeleton& Ref = Body->GetSkeletalMeshAsset()->GetRefSkeleton();
		const int32 Bone = Ref.FindBoneIndex(TEXT("gun"));
		if (Bone == INDEX_NONE) return nullptr;
		// in the rest pose the weapon points the way the model faces (+Y); keep that offset from the bone
		const FTransform Rest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, Bone);
		const FTransform Want(FRotator(0.f, 90.f, 0.f), Rest.GetLocation());
		USceneComponent* Root = NewObject<USceneComponent>(Owner);
		Root->SetupAttachment(Body, TEXT("gun"));
		Root->SetRelativeTransform(Want.GetRelativeTransform(Rest));
		Root->RegisterComponent();
		USceneComponent* Tip = NewObject<USceneComponent>(Owner);
		Tip->SetupAttachment(Root);
		Tip->RegisterComponent();
		FVector Muzzle;
		float Top;
		const FLOWeapon& W = ALOPlayer::Weapons[Weapon];
		if (LOGunModel::Spawn(Owner, Root, W.Model, W.ModelLength, Muzzle, Top)) Tip->SetRelativeLocation(Muzzle);
		else Tip->SetRelativeLocation(FVector(W.ModelLength * 0.7f, 0, 8.f));
		OutMuzzle = Tip;
		return Root;
	}

	UStaticMeshComponent* ViewPart(AActor* Owner, USceneComponent* Parent, const FString& Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/LegonOps/View/%s.%s"), *Name, *Name);
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh) return nullptr;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
		C->SetStaticMesh(Mesh);
		C->SetupAttachment(Parent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetLightingChannels(true, true, false);   // channel 1 is a soft light only the first-person view gets
		C->RegisterComponent();
		Owner->AddInstanceComponent(C);
		return C;
	}

	UStaticMeshComponent* AttachArms(AActor* Owner, USceneComponent* GunRoot, int32 Weapon, int32 Student)
	{
		const TCHAR* Names[3] = { TEXT("Rifle"), TEXT("Shotgun"), TEXT("Pistol") };
		UStaticMesh* Mesh = nullptr;
		for (const FAssetData& A : Assets(TEXT("/Game/LegonOps/Students/Arms")))
			if (A.AssetClassPath == UStaticMesh::StaticClass()->GetClassPathName() && A.AssetName.ToString().Contains(Names[Weapon])) Mesh = Cast<UStaticMesh>(A.GetAsset());
		if (!Mesh) return nullptr;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
		C->SetStaticMesh(Mesh);
		C->SetupAttachment(GunRoot);
		C->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		const FLOStudentInfo& S = All()[FMath::Clamp(Student, 0, All().Num() - 1)];
		const TArray<FName> Slots = C->GetMaterialSlotNames();
		for (int32 i = 0; i < Slots.Num(); i++)
		{
			const FString N = Slots[i].ToString();
			C->SetMaterial(i, LO::Mat(N.Contains(TEXT("Skin")) ? S.Skin : N.Contains(TEXT("Sleeve")) ? S.Sleeve : FLinearColor(0.035f, 0.035f, 0.038f)));
		}
		C->RegisterComponent();
		Owner->AddInstanceComponent(C);
		return C;
	}
}
