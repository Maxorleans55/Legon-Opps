#include "LOSound.h"
#include "Sound/SoundWaveProcedural.h"
#include "Sound/SoundAttenuation.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/Package.h"

namespace
{
	constexpr int32 Rate = 22050;
	TMap<FName, TArray<int16>> Clips;
	USoundAttenuation* Attenuation = nullptr;

	void Store(FName Name, const TArray<float>& Data)
	{
		TArray<int16>& Out = Clips.FindOrAdd(Name);
		Out.SetNum(Data.Num());
		for (int32 i = 0; i < Data.Num(); i++) Out[i] = int16(FMath::Clamp(Data[i], -1.f, 1.f) * 32000.f);
	}

	void Shot(FName Name, float Dur, float Bright, float Thump, float Vol)
	{
		const int32 Total = FMath::CeilToInt(Dur * Rate);
		TArray<float> D;
		D.SetNumZeroed(Total);
		FRandomStream Rnd(GetTypeHash(Name));
		float Lp = 0.f;
		for (int32 i = 0; i < Total; i++)
		{
			const float T = float(i) / Rate;
			const float Env = FMath::Min(1.f, T / 0.002f) * FMath::Exp(-T / (Dur * 0.22f));
			const float A = FMath::Lerp(Bright, 0.04f, FMath::Clamp(T / Dur, 0.f, 1.f));
			Lp += (Rnd.FRand() * 2.f - 1.f - Lp) * A;
			const float Body = Thump > 0.f ? FMath::Sin(2.f * PI * Thump * T * (1.f - T * 0.6f)) * FMath::Exp(-T / (Dur * 0.3f)) : 0.f;
			D[i] = (Lp * 1.6f + Body * 0.8f) * Env * Vol;
		}
		Store(Name, D);
	}

	float Wave(int32 Type, float Ph)
	{
		const float S = FMath::Sin(Ph * 2.f * PI);
		if (Type == 1) return S >= 0 ? 0.6f : -0.6f;
		if (Type == 2) return 1.f - 4.f * FMath::Abs(FMath::Fmod(Ph + 0.25f, 1.f) - 0.5f);
		if (Type == 3) return 2.f * FMath::Fmod(Ph, 1.f) - 1.f;
		return S;
	}

	void Make(FName Name, std::initializer_list<float> Notes, float Step, float Dur, int32 Type)
	{
		const int32 Count = int32(Notes.size());
		const int32 Total = FMath::CeilToInt((Step * (Count - 1) + Dur + 0.05f) * Rate);
		TArray<float> D;
		D.SetNumZeroed(Total);
		int32 n = 0;
		for (float F : Notes)
		{
			const int32 Start = FMath::RoundToInt(Step * n * Rate), Len = FMath::RoundToInt(Dur * Rate);
			for (int32 i = 0; i < Len && Start + i < Total; i++)
			{
				const float T = float(i) / Rate;
				const float Env = FMath::Min(1.f, T / 0.01f) * FMath::Exp(-T / (Dur * 0.35f));
				D[Start + i] += Wave(Type, F * T) * Env * 0.35f;
			}
			n++;
		}
		Store(Name, D);
	}

	USoundWaveProcedural* MakeWave(FName Name)
	{
		const TArray<int16>* Pcm = Clips.Find(Name);
		if (!Pcm || Pcm->Num() == 0) return nullptr;
		USoundWaveProcedural* W = NewObject<USoundWaveProcedural>(GetTransientPackage());
		W->SetSampleRate(Rate);
		W->NumChannels = 1;
		W->Duration = float(Pcm->Num()) / Rate;
		W->SoundGroup = SOUNDGROUP_Default;
		W->bLooping = false;
		W->QueueAudio(reinterpret_cast<const uint8*>(Pcm->GetData()), Pcm->Num() * sizeof(int16));
		return W;
	}
}

void LOSound::Init()
{
	if (Clips.Num() > 0) return;
	Shot("rifle", 0.32f, 0.55f, 70.f, 0.9f);
	Shot("pistol", 0.22f, 0.45f, 110.f, 0.75f);
	Shot("shotgun", 0.5f, 0.35f, 55.f, 1.f);
	Shot("enemy", 0.28f, 0.25f, 80.f, 0.45f);
	Shot("boom", 1.3f, 0.12f, 38.f, 1.f);
	Shot("step", 0.07f, 0.12f, 95.f, 0.3f);
	Shot("impact", 0.08f, 0.7f, 0.f, 0.35f);
	Shot("magout", 0.09f, 0.65f, 260.f, 0.5f);
	Shot("magin", 0.12f, 0.5f, 170.f, 0.7f);
	Shot("rack", 0.13f, 0.8f, 230.f, 0.6f);
	Shot("shell", 0.07f, 0.6f, 330.f, 0.5f);
	Shot("cloth", 0.22f, 0.10f, 0.f, 0.5f);
	Make("hit", { 1800.f }, 0.02f, 0.05f, 1);
	Make("hurt", { 220.f, 180.f }, 0.05f, 0.12f, 3);
	Make("reload", { 900.f, 600.f, 1300.f }, 0.18f, 0.05f, 1);
	Make("empty", { 2400.f }, 0.02f, 0.03f, 1);
	Make("jump", { 330.f, 495.f }, 0.05f, 0.09f, 2);
	Make("land", { 180.f }, 0.06f, 0.08f, 2);
	Make("go", { 1046.f }, 0.4f, 0.35f, 1);
	Make("target", { 880.f, 1319.f }, 0.1f, 0.18f, 0);
	Make("win", { 523.f, 659.f, 784.f, 1046.f, 784.f, 1046.f }, 0.12f, 0.3f, 2);
	Make("lose", { 523.f, 466.f, 415.f, 349.f }, 0.18f, 0.35f, 3);
	Make("click", { 1200.f }, 0.03f, 0.04f, 1);
	Make("whoosh", { 400.f, 300.f }, 0.04f, 0.12f, 3);

	Attenuation = NewObject<USoundAttenuation>(GetTransientPackage());
	Attenuation->Attenuation.bAttenuate = true;
	Attenuation->Attenuation.bSpatialize = true;
	Attenuation->Attenuation.FalloffDistance = 9000.f;
	Attenuation->Attenuation.AttenuationShapeExtents = FVector(400.f, 0.f, 0.f);
	Attenuation->AddToRoot();
}

void LOSound::Play(const UObject* WorldContext, FName Name, float Pitch, float Volume)
{
	if (USoundWaveProcedural* W = MakeWave(Name)) UGameplayStatics::PlaySound2D(WorldContext, W, Volume, Pitch);
}

void LOSound::PlayAt(const UObject* WorldContext, FName Name, const FVector& Where, float Volume)
{
	if (USoundWaveProcedural* W = MakeWave(Name)) UGameplayStatics::PlaySoundAtLocation(WorldContext, W, Where, Volume, 1.f, 0.f, Attenuation);
}
