// Legon Ops - owns the game: loading the campus, the menus, mission select, waves of hostile soldiers,
// hold-the-zone objectives, scoring, kill streaks, drops, death and results. Missions are written as data.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "LOGameMode.generated.h"

class ALOCampus;
class ALOPlayer;
class ALOSoldier;
class ACameraActor;

struct FLOMission
{
	int32 Id;
	const TCHAR* Name;
	const TCHAR* Brief;
	TArray<FString> Landmarks;
	float Radius;          // metres
	TArray<int32> Waves;   // hostiles per wave
	float Hold;            // seconds to hold the zone after the waves (0 = none)
	float Accuracy;        // enemy accuracy scale
};

struct FLOButton
{
	FString Label;
	FName Id;
	bool bPrimary = false;
	bool bEnabled = true;
	const TCHAR* Icon = nullptr;   // a picture from Art/UI
};

/** A setting: a label with either a few choices side by side or a scale from 1 to Steps. Clicking sends "Key=value" */
struct FLORow
{
	FString Label, Key;
	int32 Value = 0;
	TArray<FString> Options;
	int32 Steps = 0;
};

/** What the HUD shows in the centre panel (menus, loading, results) */
struct FLOCard
{
	bool bOpen = false;
	FString Kicker, Title, Note;
	float TitleScale = 2.f;
	bool bSpinner = false;
	TArray<FString> Lines;
	TArray<TPair<FString, FString>> Stats;
	FString TotalLabel, TotalValue;
	TArray<FLOButton> Buttons;
	TArray<FLORow> Rows;
	bool bRowsLast = false;
	bool bKeys = false;      // the values in Stats are keys, separated by | (a ~ in front means plain words)
	bool bMissions = false;  // the mission pictures
	int32 Serial = 0;   // changes with every new card, so the HUD can play its entrance
	bool bStudents = false;
	bool bLobby = false;   // the main menu: student in the centre, PLAY bottom right
	void Reset() { const int32 Next = Serial + 1; *this = FLOCard(); Serial = Next; bOpen = true; }
};

/** A kill award shown under the crosshair (DOUBLE KILL, HEADSHOT...) */
struct FLOMedal { FString Text; int32 Points = 0; float Age = 0.f; };
struct FLOFeed { FString Text; FLinearColor Color; float Age = 0.f; };

UCLASS()
class LEGONOPS_API ALOPlayerController : public APlayerController
{
	GENERATED_BODY()
public:
	ALOPlayerController();
	void SetMenuMode(bool bMenu);
};

UCLASS()
class LEGONOPS_API ALOGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ALOGameMode();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override {}

	static const TArray<FLOMission>& Missions();

	// called by the player and the HUD
	void OnSoldierHit(ALOSoldier* S, bool bHead, bool bKilled);
	void OnPlayerHurt(const FVector& From);
	void OnPlayerDied();
	void OnButton(FName Id);

	// read by the HUD
	enum class EState : uint8 { Loading, Menu, Briefing, Playing, Paused, Done };
	EState State = EState::Loading;
	FLOCard Card;
	TArray<FLOFeed> Feed;
	TArray<FLOMedal> Medals;
	int32 PopScore = 0;       // points earned in the last moments, shown beside the crosshair
	float PopLeft = 0.f;
	FString Objective, ScoreLine, Hint, FlashTitle, FlashSub;
	float FlashLeft = 0.f, HitMarker = 0.f, HurtLeft = 0.f, HurtAngle = 0.f, UavLeft = 0.f;
	bool bHitKill = false, bMapOpen = false;
	int32 Wave = 0, Kills = 0, Headshots = 0, Score = 0;
	const FLOMission* Mission = nullptr;
	FVector Center = FVector::ZeroVector;
	FVector ZoneCenter = FVector::ZeroVector;
	float ZoneRadius = 1200.f;
	bool bZone = false;
	FString TargetKey;

	// streaks: earned by kills without dying, called in with 4 and 5
	static constexpr int32 UavKills = 3;
	static constexpr int32 StrikeKills = 6;
	int32 Streak = 0;
	bool bUavReady = false, bStrikeReady = false;
	/** Total points over every mission: the player's level */
	static int32 Xp();
	static constexpr int32 XpPerLevel = 1500;
	/** Best score in a mission, 0 if it was never finished */
	static int32 Best(int32 Id);

	UPROPERTY() TObjectPtr<ALOCampus> Campus;
	UPROPERTY() TObjectPtr<ALOPlayer> Player;
	UPROPERTY() TArray<TObjectPtr<ALOSoldier>> Soldiers;

	/** Soldiers the radar may show: firing in the last 2 s, closer than 20 m, or any while a UAV is up */
	bool RadarShows(const ALOSoldier* S) const;

private:
	UPROPERTY() TObjectPtr<ACameraActor> MenuCam;
	UPROPERTY() TArray<TObjectPtr<AActor>> MissionActors;
	UPROPERTY() TObjectPtr<AActor> Preview;
	int32 PreviewStudent = -1;

	struct FDrop { TWeakObjectPtr<AActor> Actor; bool bMedkit; float Life; };
	TArray<FDrop> Drops;
	float Elapsed = 0.f, HoldLeft = 0.f, WaveBreak = 0.f, LoadDelay = 0.f, BriefLeft = 0.f;
	int32 PendingMission = 0;
	float LastKill = -99.f;
	int32 Chain = 0;
	TArray<TPair<float, FVector>> Shells;   // air strike: seconds left, where
	bool bBuilt = false;

	ALOPlayerController* Pc() const;
	void SetupWorld();
	void BuildCampus();
	void ShowMenu();
	void ShowMissions();
	void ShowControls();
	void ShowAim();
	void ShowPaused();
	void ApplyBlur();
	void ShowGraphics();
	void ShowStudents();
	void SetOption(const FString& Key, int32 Value);
	/** The chosen student standing beside the menu */
	void TickPreview();
	void BeginMission(int32 Id);
	void StartMission();
	void EndMission();
	void Complete();
	void Killed();
	void TogglePause();
	void SpawnWave();
	void SpawnReinforcement();
	void SpawnDrop(const FVector& At, bool bMedkit);
	void TickDrops(float Dt);
	void MakeZone();
	void Fence();
	void Flash(const FString& Title, const FString& Sub, float Seconds);
	void AddFeed(const FString& Text, const FLinearColor& Color);
	void ApplyQuality(int32 Level);
	static void AddXp(int32 Points);
	void Award(const FString& Text, int32 Points);
	void CallUav();
	void CallStrike();
	void TickStreaks(float Dt);
	AActor* NewMissionActor(const FVector& At);

	bool SpotClear(FVector& P) const;
	FVector FreeSpot(const FVector& Wish, float MaxR) const;
	float GroundZ(const FVector& P) const;

	static int32 Unlocked();
	static void SetUnlocked(int32 V);
	static void SetBest(int32 Id, int32 S);
	static FString FormatTime(float T);
};
