#include "LOGameMode.h"
#include "LOCampus.h"
#include "LOCommon.h"
#include "LOHUD.h"
#include "LOPlayer.h"
#include "LOSoldier.h"
#include "LOSound.h"
#include "LOStudents.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/ConfigCacheIni.h"

// ------------------------------------------------------------------------------------------------ missions
const TArray<FLOMission>& ALOGameMode::Missions()
{
	static const TArray<FLOMission> M = {
		{ 1, TEXT("Library Siege"), TEXT("Hostiles have taken the area around the Balme Library. Clear them out."), { TEXT("balme") }, 120, { 4, 6 }, 0, 0.8f },
		{ 2, TEXT("Hill Assault"), TEXT("Push up Legon Hill and secure the Great Hall."), { TEXT("greathall") }, 130, { 5, 7 }, 0, 0.9f },
		{ 3, TEXT("Vandal City"), TEXT("Clear the grounds of Commonwealth Hall, then hold them."), { TEXT("fairground") }, 130, { 5, 7 }, 30, 0.95f },
		{ 4, TEXT("Hall to Hall"), TEXT("Fight between Akuafo Hall and Legon Hall."), { TEXT("workshop"), TEXT("icelake") }, 150, { 6, 8, 8 }, 0, 1.f },
		{ 5, TEXT("Main Gate"), TEXT("Hold the Main Gate on University Avenue."), { TEXT("archway"), TEXT("jqb") }, 140, { 6, 8 }, 45, 1.f },
		{ 6, TEXT("Market Sweep"), TEXT("Sweep the Night Market area."), { TEXT("market") }, 130, { 7, 9 }, 0, 1.05f },
		{ 7, TEXT("Stadium"), TEXT("Take the Athletic Oval and the stadium."), { TEXT("oval"), TEXT("stadium") }, 170, { 8, 10 }, 40, 1.1f },
		{ 8, TEXT("Last Stand"), TEXT("Final battle at the Botanical Gardens."), { TEXT("gardens") }, 170, { 8, 10, 12 }, 60, 1.15f },
	};
	return M;
}

// ------------------------------------------------------------------------------------------------ controller
ALOPlayerController::ALOPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
}

void ALOPlayerController::SetMenuMode(bool bMenu)
{
	bShowMouseCursor = bMenu;
	bEnableClickEvents = bMenu;
	if (bMenu)
	{
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(Mode);
	}
	else SetInputMode(FInputModeGameOnly());
}

// ------------------------------------------------------------------------------------------------ setup
ALOGameMode::ALOGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	DefaultPawnClass = nullptr;
	PlayerControllerClass = ALOPlayerController::StaticClass();
	HUDClass = ALOHUD::StaticClass();
}

ALOPlayerController* ALOGameMode::Pc() const { return Cast<ALOPlayerController>(GetWorld()->GetFirstPlayerController()); }

void ALOGameMode::BeginPlay()
{
	Super::BeginPlay();
	LOSound::Init();
	SetupWorld();

	// first run: measure the computer and pick graphics settings to match (changeable in the menu)
	UGameUserSettings* S = UGameUserSettings::GetGameUserSettings();
	bool bDone = false;
	GConfig->GetBool(TEXT("LegonOps"), TEXT("Benchmarked"), bDone, GGameUserSettingsIni);
	if (S && !bDone)
	{
		S->RunHardwareBenchmark();
		S->ApplyHardwareBenchmarkResults();
		GConfig->SetBool(TEXT("LegonOps"), TEXT("Benchmarked"), true, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	State = EState::Loading;
	Card.Reset();
	Card.Kicker = TEXT("UNIVERSITY OF GHANA, LEGON");
	Card.Title = TEXT("Legon Ops");
	Card.TitleScale = 3.f;
	Card.bSpinner = true;
	Card.Lines.Add(TEXT("Building the real Legon campus..."));
	LoadDelay = 0.25f;   // let the loading card draw before the build blocks for a moment
	if (ALOPlayerController* P = Pc()) { P->SetMenuMode(true); if (MenuCam) P->SetViewTarget(MenuCam); }
}

void ALOGameMode::SetupWorld()
{
	UWorld* W = GetWorld();
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Accra late-afternoon sun, sky, sky light and a light haze
	ADirectionalLight* Sun = W->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-40.f, 128.f, 0.f), P);
	if (Sun)
	{
		Sun->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
		{
			L->SetIntensity(9.f);
			L->SetLightColor(FLinearColor(1.f, 0.90f, 0.74f));
			L->SetAtmosphereSunLight(true);
			L->SetDynamicShadowDistanceMovableLight(12000.f);
			L->SetDynamicShadowCascades(3);
			L->SetForwardShadingPriority(1);   // this one is the sun; the fill light below is not
		}
	}
	// a weak cool light from the other side, without shadows, so walls in the shade keep their shape
	if (ADirectionalLight* Fill = W->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-24.f, -58.f, 0.f), P))
	{
		Fill->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(Fill->GetLightComponent()))
		{
			L->SetIntensity(1.1f);
			L->SetLightColor(FLinearColor(0.72f, 0.82f, 1.f));
			L->SetAtmosphereSunLight(false);
			L->SetCastShadows(false);
			L->SetSpecularScale(0.f);
		}
	}
	AActor* Sky = W->SpawnActor<AActor>(ASkyAtmosphere::StaticClass(), FTransform::Identity, P);
	ASkyLight* SkyLight = W->SpawnActor<ASkyLight>(FVector(0, 0, 500), FRotator::ZeroRotator, P);
	if (SkyLight)
	{
		SkyLight->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		USkyLightComponent* L = SkyLight->GetLightComponent();
		L->SetIntensity(1.6f);   // stands in for bounced light: there is no Lumen on built-in graphics
		L->SetLowerHemisphereColor(FLinearColor(0.10f, 0.12f, 0.06f));   // light coming back up from the grass
		L->SetRealTimeCaptureEnabled(true);   // through the setter: writing the flag alone left the sky light black
		L->RecaptureSky();
	}
	AExponentialHeightFog* Fog = W->SpawnActor<AExponentialHeightFog>(FVector::ZeroVector, FRotator::ZeroRotator, P);
	if (Fog)
	{
		Fog->GetComponent()->SetFogDensity(0.008f);
		Fog->GetComponent()->SetFogHeightFalloff(0.05f);
		Fog->GetComponent()->SetFogInscatteringColor(FLinearColor(0.55f, 0.68f, 0.85f));
	}
	(void)Sky;

	// the picture: steady exposure (no washed-out grass), a warm grade, soft contact shadows, a little bloom
	if (APostProcessVolume* Pp = W->SpawnActor<APostProcessVolume>(FVector::ZeroVector, FRotator::ZeroRotator, P))
	{
		Pp->bUnbound = true;
		FPostProcessSettings& S = Pp->Settings;
		S.bOverride_AutoExposureMinBrightness = S.bOverride_AutoExposureMaxBrightness = S.bOverride_AutoExposureBias = true;
		S.AutoExposureMinBrightness = 1.0f;
		S.AutoExposureMaxBrightness = 2.0f;
		S.AutoExposureBias = 0.5f;
		S.bOverride_ColorSaturation = S.bOverride_ColorContrast = true;
		S.ColorSaturation = FVector4(1.08, 1.08, 1.08, 1.0);
		S.ColorContrast = FVector4(1.06, 1.06, 1.06, 1.0);
		S.bOverride_AmbientOcclusionIntensity = S.bOverride_AmbientOcclusionRadius = true;
		S.AmbientOcclusionIntensity = 0.75f;
		S.AmbientOcclusionRadius = 150.f;
		S.bOverride_BloomIntensity = S.bOverride_VignetteIntensity = true;
		S.BloomIntensity = 0.5f;
		S.VignetteIntensity = 0.35f;
	}
	ApplyBlur();

	MenuCam = W->SpawnActor<ACameraActor>(FVector(0, -26000, 12000), FRotator(-20, 90, 0), P);
	if (MenuCam)
	{
		MenuCam->GetCameraComponent()->SetFieldOfView(75.f);
		// no black bars: the menus were drawn inside them while the mouse was measured over the whole window
		MenuCam->GetCameraComponent()->SetConstraintAspectRatio(false);
	}
}

void ALOGameMode::BuildCampus()
{
	bBuilt = true;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Campus = GetWorld()->SpawnActor<ALOCampus>(FVector::ZeroVector, FRotator::ZeroRotator, P);
	FString Err;
	if (!Campus || !Campus->Load(Err))
	{
		Card.Reset();
		Card.Title = TEXT("Campus data missing");
		Card.Lines.Add(Err);
		Card.Lines.Add(TEXT("Copy legon-campus.json into Content/LegonOps and start again."));
		return;
	}
	Campus->Build();
	ShowMenu();
}

// ------------------------------------------------------------------------------------------------ menus
void ALOGameMode::ShowMenu()
{
	EndMission();
	State = EState::Menu;
	if (ALOPlayerController* P = Pc()) P->SetMenuMode(true);
	const int32 Next = FMath::Min(Unlocked(), Missions().Num());
	Card.Reset();
	Card.Kicker = TEXT("UNIVERSITY OF GHANA, LEGON");
	Card.bLobby = true;
	Card.Title = TEXT("Legon Ops");
	Card.TitleScale = 3.f;
	Card.Buttons.Add({ Unlocked() > 1 ? FString(TEXT("Continue")) : FString(TEXT("Play")), TEXT("play"), true, true, TEXT("T_LOIcPlay") });
	Card.Note = FString::FromInt(Next);
	Card.Buttons.Add({ TEXT("Missions"), TEXT("missions"), false, true, TEXT("T_LOIcMissions") });
	Card.Buttons.Add({ TEXT("Your student"), TEXT("students"), false, true, TEXT("T_LOIcStudent") });
	Card.Buttons.Add({ TEXT("Controls"), TEXT("controls"), false, true, TEXT("T_LOIcControls") });
	Card.Buttons.Add({ TEXT("Aim"), TEXT("aimset"), false, true, TEXT("T_LOIcAim") });
	Card.Buttons.Add({ TEXT("Graphics"), TEXT("graphics"), false, true, TEXT("T_LOIcGraphics") });
	Card.Buttons.Add({ TEXT("Quit"), TEXT("quit"), false, true, TEXT("T_LOIcQuit") });
}

void ALOGameMode::ShowMissions()
{
	Card.Reset();
	Card.bMissions = true;
	Card.Title = TEXT("Missions");
	Card.Lines.Add(TEXT("Finish a mission to unlock the next one"));
	for (const FLOMission& M : Missions())
		Card.Buttons.Add({ M.Name, FName(*FString::Printf(TEXT("m%d"), M.Id)), M.Id == Unlocked(), M.Id <= Unlocked() });
	Card.Buttons.Add({ TEXT("Back"), TEXT("back"), false, true, TEXT("T_LOIcBack") });
}

void ALOGameMode::ShowStudents()
{
	Card.Reset();
	Card.bStudents = true;
	Card.Title = TEXT("Your student");
	const TArray<FLOStudentInfo>& All = LOStudents::All();
	for (int32 i = 0; i < All.Num(); i++)
		Card.Buttons.Add({ All[i].Name, FName(*FString::Printf(TEXT("s%d"), i)), i == LOStudents::Selected() });
	Card.Rows.Add({ TEXT("Camera (V in play)"), TEXT("camera"), LOStudents::ThirdPerson() ? 1 : 0, { TEXT("First person"), TEXT("Third person") } });
	Card.Buttons.Add({ TEXT("Back"), TEXT("back"), false, true, TEXT("T_LOIcBack") });
}

void ALOGameMode::TickPreview()
{
	const bool bShow = State == EState::Menu && MenuCam;
	if (Campus) Campus->bShowLabels = !bShow;
	if (!bShow || PreviewStudent != LOStudents::Selected())
	{
		if (Preview) Preview->Destroy();
		Preview = nullptr;
		PreviewStudent = -1;
	}
	if (!bShow) return;
	const FVector Eye = MenuCam->GetActorLocation(), F = MenuCam->GetActorForwardVector(), R = MenuCam->GetActorRightVector(), U = MenuCam->GetActorUpVector();
	if (!Preview)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Preview = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform(Eye), P);
		USceneComponent* Root = NewObject<USceneComponent>(Preview);
		Preview->SetRootComponent(Root);
		Root->RegisterComponent();
		PreviewStudent = LOStudents::Selected();
		if (USkeletalMeshComponent* B = LOStudents::Build(Preview, Root, PreviewStudent))
		{
			USceneComponent* Tip = nullptr;
			LOStudents::AttachGun(Preview, B, 0, Tip);
		}
		// a warm key light and a cool rim, so the student reads whichever way the sun is
		auto Light = [&](const FVector& At, float Candelas, const FLinearColor& Col)
		{
			UPointLightComponent* L = NewObject<UPointLightComponent>(Preview);
			L->SetupAttachment(Root);
			L->SetRelativeLocation(At);
			L->SetIntensityUnits(ELightUnits::Candelas);
			L->SetIntensity(Candelas);
			L->SetAttenuationRadius(900.f);
			L->SetLightColor(Col);
			L->SetCastShadows(false);
			L->RegisterComponent();
		};
		Light(FVector(230, -120, 230), 46.f, FLinearColor(1.f, 0.90f, 0.76f));
		Light(FVector(-160, 150, 220), 40.f, FLinearColor(0.55f, 0.72f, 1.f));
	}
	// stands upright on the screen, turned a little towards the menu, swaying slowly
	const FVector At = Eye + F * 340.f + R * (Card.bLobby ? 22.f : 118.f) - U * 112.f;
	const float Turn = 28.f + 8.f * FMath::Sin(GetWorld()->GetRealTimeSeconds() * 0.5f);
	const FQuat Base = FRotationMatrix::MakeFromXZ(-F, U).ToQuat();
	Preview->SetActorLocationAndRotation(At, Base * FQuat(FVector::UpVector, FMath::DegreesToRadians(Turn)));
}

void ALOGameMode::ShowControls()
{
	Card.Reset();
	Card.Title = TEXT("Controls");
	Card.bKeys = true;
	Card.Stats.Add({ TEXT("Move"), TEXT("W|A|S|D|~or|Arrows") });
	Card.Stats.Add({ TEXT("Jump"), TEXT("Space") });
	Card.Stats.Add({ TEXT("Sprint"), TEXT("Shift") });
	Card.Stats.Add({ TEXT("Crouch, or slide while sprinting"), TEXT("C|~or|Ctrl") });
	Card.Stats.Add({ TEXT("Fire"), TEXT("Left click") });
	Card.Stats.Add({ TEXT("Aim"), TEXT("Right click") });
	Card.Stats.Add({ TEXT("Reload"), TEXT("R") });
	Card.Stats.Add({ TEXT("Rifle, shotgun, sidearm"), TEXT("1|2|3|~or|Wheel") });
	Card.Stats.Add({ TEXT("Grenade: hold to aim, let go to throw"), TEXT("G") });
	Card.Stats.Add({ TEXT("Call in UAV, air strike"), TEXT("4|5") });
	Card.Stats.Add({ TEXT("First or third person"), TEXT("V") });
	Card.Stats.Add({ TEXT("Campus map, next landmark"), TEXT("M|N") });
	Card.Stats.Add({ TEXT("Pause"), TEXT("P") });
	Card.Note = TEXT("A gamepad works too. Health returns after a few seconds out of fire.");
	Card.Buttons.Add({ TEXT("Back"), TEXT("back"), false, true, TEXT("T_LOIcBack") });
}

// every button steps its own value on and shows it
void ALOGameMode::ShowAim()
{
	const FLOAimPrefs& A = FLOAimPrefs::Get();
	const TArray<FString> OffOn = { TEXT("Off"), TEXT("On") };
	Card.Reset();
	Card.Title = TEXT("Aim");
	Card.Rows.Add({ TEXT("Mouse speed"), TEXT("aimspeed"), A.Speed, {}, 10 });
	Card.Rows.Add({ TEXT("Mouse speed when aiming"), TEXT("aimads"), A.AdsSpeed, {}, 10 });
	Card.Rows.Add({ TEXT("Aim assist"), TEXT("aimhelp"), A.Assist, { TEXT("Off"), TEXT("Light"), TEXT("Full") } });
	Card.Rows.Add({ TEXT("Right click"), TEXT("aimtoggle"), A.bToggleAds ? 1 : 0, { TEXT("Hold to aim"), TEXT("Press to aim") } });
	Card.Rows.Add({ TEXT("Fire by itself on a target"), TEXT("aimauto"), A.bAutoFire ? 1 : 0, OffOn });
	Card.Rows.Add({ TEXT("Motion blur"), TEXT("aimblur"), A.bBlur ? 1 : 0, OffOn });
	Card.Buttons.Add({ TEXT("Back"), TEXT("back"), false, true, TEXT("T_LOIcBack") });
}

void ALOGameMode::ApplyBlur()
{
	for (TActorIterator<APostProcessVolume> It(GetWorld()); It; ++It)
	{
		FPostProcessSettings& S = It->Settings;
		S.bOverride_MotionBlurAmount = S.bOverride_MotionBlurMax = S.bOverride_MotionBlurTargetFPS = true;
		S.MotionBlurAmount = FLOAimPrefs::Get().bBlur ? 0.35f : 0.f;   // short: enough to join the frames, not enough to hide a target
		S.MotionBlurMax = 3.f;
		S.MotionBlurTargetFPS = 30;
	}
}

void ALOGameMode::ShowGraphics()
{
	Card.Reset();
	Card.Title = TEXT("Graphics");
	const UGameUserSettings* S = UGameUserSettings::GetGameUserSettings();
	Card.Rows.Add({ TEXT("Quality"), TEXT("quality"), S ? S->GetOverallScalabilityLevel() : -1, { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic") } });
	Card.Note = TEXT("Low or Medium keeps it smooth on built-in graphics. The frame rate is top right.");
	Card.Buttons.Add({ TEXT("Back"), TEXT("back"), false, true, TEXT("T_LOIcBack") });
}

void ALOGameMode::ApplyQuality(int32 Level)
{
	if (UGameUserSettings* S = UGameUserSettings::GetGameUserSettings())
	{
		S->SetOverallScalabilityLevel(Level);
		S->ApplySettings(false);
	}
}

void ALOGameMode::SetOption(const FString& Key, int32 Value)
{
	const int32 Keep = Card.Serial;   // the same screen again, so its entrance does not replay
	if (Key == TEXT("quality"))
	{
		ApplyQuality(Value);
		if (State == EState::Paused) ShowPaused(); else ShowGraphics();
	}
	else if (Key == TEXT("camera")) { LOStudents::SetThirdPerson(Value > 0); ShowStudents(); }
	else
	{
		FLOAimPrefs& A = FLOAimPrefs::Get();
		if (Key == TEXT("aimspeed")) A.Speed = FMath::Clamp(Value, 1, 10);
		else if (Key == TEXT("aimads")) A.AdsSpeed = FMath::Clamp(Value, 1, 10);
		else if (Key == TEXT("aimhelp")) A.Assist = FMath::Clamp(Value, 0, 2);
		else if (Key == TEXT("aimtoggle")) A.bToggleAds = Value > 0;
		else if (Key == TEXT("aimauto")) A.bAutoFire = Value > 0;
		else if (Key == TEXT("aimblur")) { A.bBlur = Value > 0; ApplyBlur(); }
		A.Save();
		ShowAim();
	}
	Card.Serial = Keep;
}

void ALOGameMode::OnButton(FName Id)
{
	LOSound::Play(this, "click", 1.f, 0.5f);
	const FString S = Id.ToString();
	FString Key, Value;
	if (S.Split(TEXT("="), &Key, &Value)) SetOption(Key, FCString::Atoi(*Value));
	else if (S == TEXT("play")) BeginMission(FMath::Min(Unlocked(), Missions().Num()));
	else if (S == TEXT("missions")) ShowMissions();
	else if (S == TEXT("controls")) ShowControls();
	else if (S == TEXT("graphics")) ShowGraphics();
	else if (S == TEXT("students")) ShowStudents();
	else if (S.StartsWith(TEXT("s")) && S.Len() == 2) { const int32 Keep = Card.Serial; LOStudents::Select(FCString::Atoi(*S.Mid(1))); ShowStudents(); Card.Serial = Keep; }
	else if (S == TEXT("aimset")) ShowAim();
	else if (S == TEXT("back") && State == EState::Paused) ShowPaused();
	else if (S == TEXT("back") || S == TEXT("menu")) ShowMenu();
	else if (S == TEXT("quit")) UKismetSystemLibrary::QuitGame(this, Pc(), EQuitPreference::Quit, false);
	else if (S.StartsWith(TEXT("m")) && S.Len() == 2) BeginMission(FCString::Atoi(*S.Mid(1)));
	else if (S == TEXT("next") && Mission) BeginMission(Mission->Id + 1);
	else if ((S == TEXT("replay") || S == TEXT("retry") || S == TEXT("restart")) && Mission) BeginMission(Mission->Id);
	else if (S == TEXT("resume")) TogglePause();
}

// ------------------------------------------------------------------------------------------------ missions
void ALOGameMode::BeginMission(int32 Id)
{
	EndMission();
	Mission = &Missions()[FMath::Clamp(Id - 1, 0, Missions().Num() - 1)];
	State = EState::Briefing;
	Card.Reset();
	Card.Kicker = FString::Printf(TEXT("MISSION %d"), Mission->Id);
	Card.Title = Mission->Name;
	Card.Lines.Add(Mission->Brief);
	BriefLeft = 1.4f;
}

void ALOGameMode::StartMission()
{
	UWorld* W = GetWorld();
	Center = FVector(0, 0, Campus->GroundZ(FVector::ZeroVector));
	TargetKey.Empty();
	for (const FString& K : Mission->Landmarks)
		if (const FLOLandmark* L = Campus->FindLandmark(K)) { Center = L->Pos; TargetKey = K; break; }
	Fence();

	const float R = Mission->Radius * 100.f;
	const FVector Start = FreeSpot(Center + FVector(-R * 0.35f, R * 0.35f, 0.f), 4000.f);
	const FVector Face = Center - Start;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Player = W->SpawnActor<ALOPlayer>(Start + FVector(0, 0, 100), FRotator::ZeroRotator, P);
	if (ALOPlayerController* Ctl = Pc())
	{
		Ctl->Possess(Player);
		Ctl->SetViewTarget(Player);
		Ctl->SetMenuMode(false);
	}
	Player->Spawn(Start, Face.SizeSquared2D() > 1.f ? Face.Rotation().Yaw : 0.f);

	Kills = Headshots = Score = Wave = 0;
	Elapsed = 0.f; HoldLeft = Mission->Hold; bZone = false;
	Streak = 0; UavLeft = 0.f; Drops.Empty(); Feed.Empty(); Medals.Empty(); Shells.Empty();
	bUavReady = bStrikeReady = false; PopScore = 0; PopLeft = 0.f; Chain = 0; LastKill = -99.f;
	ALOSoldier::TokensFree = 2 + Mission->Id / 3;
	Card.bOpen = false;
	State = EState::Playing;
	TickPreview();   // takes the menu's student away
	Player->bControl = true;
	Flash(FString::Printf(TEXT("MISSION %d"), Mission->Id), FString(Mission->Name).ToUpper(), 1.8f);
	WaveBreak = 2.5f;
}

AActor* ALOGameMode::NewMissionActor(const FVector& At)
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* A = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform(At), P);
	USceneComponent* Root = NewObject<USceneComponent>(A);
	A->SetRootComponent(Root);
	Root->RegisterComponent();
	A->SetActorLocation(At);
	MissionActors.Add(A);
	return A;
}

// An invisible wall ring around the battle area
void ALOGameMode::Fence()
{
	const float Fr = Mission->Radius * 135.f;
	AActor* A = NewMissionActor(Center);
	for (int32 i = 0; i < 64; i++)
	{
		const float Ang = i * 2.f * PI / 64.f;
		UBoxComponent* B = NewObject<UBoxComponent>(A);
		B->SetupAttachment(A->GetRootComponent());
		FVector At = Center + FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f) * Fr;
		At.Z = Campus->GroundZ(At) + 1000.f;
		B->SetWorldLocation(At);
		B->SetWorldRotation(FRotator(0, FMath::RadiansToDegrees(Ang), 0));
		B->SetBoxExtent(FVector(100.f, Fr * PI / 64.f + 100.f, 3000.f));
		B->SetCollisionProfileName(TEXT("BlockAll"));
		B->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		B->RegisterComponent();
	}
}

void ALOGameMode::SpawnWave()
{
	const int32 N = Mission->Waves[Wave];
	Campus->FlowTo(Player->FeetPosition());
	const float R = Mission->Radius * 100.f;
	for (int32 i = 0; i < N; i++)
	{
		FVector At = Center;
		for (int32 t = 0; t < 60; t++)
		{
			const float A = FMath::FRand() * 2.f * PI;
			FVector Cnd = Center + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * R * FMath::FRandRange(0.75f, 1.2f);
			if (FVector::Dist2D(Cnd, Player->FeetPosition()) < 4500.f) continue;
			if (!SpotClear(Cnd) || !Campus->CanWalkFrom(Cnd)) continue;   // never in a closed courtyard
			At = Cnd;
			break;
		}
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ALOSoldier* S = GetWorld()->SpawnActor<ALOSoldier>(At, FRotator::ZeroRotator, P);
		if (S) { S->Setup(Player, Campus, Mission->Accuracy * (1.f + Wave * 0.06f)); Soldiers.Add(S); }
	}
	Wave++;
	Flash(FString::Printf(TEXT("WAVE %d / %d"), Wave, Mission->Waves.Num()), FString::Printf(TEXT("%d hostiles incoming"), N), 1.6f);
	LOSound::Play(this, "go", 0.8f, 0.6f);
}

void ALOGameMode::SpawnReinforcement()
{
	const float R = Mission->Radius * 100.f;
	for (int32 t = 0; t < 40; t++)
	{
		const float A = FMath::FRand() * 2.f * PI;
		FVector Cnd = Center + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * R * FMath::FRandRange(0.8f, 1.1f);
		if (FVector::Dist2D(Cnd, Player->FeetPosition()) < 5000.f || !SpotClear(Cnd)) continue;
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ALOSoldier* S = GetWorld()->SpawnActor<ALOSoldier>(Cnd, FRotator::ZeroRotator, P);
		if (S) { S->Setup(Player, Campus, Mission->Accuracy * 1.1f); Soldiers.Add(S); }
		return;
	}
}

void ALOGameMode::OnSoldierHit(ALOSoldier* S, bool bHead, bool bKilled)
{
	HitMarker = 0.25f;
	bHitKill = bKilled;
	if (!bKilled || State != EState::Playing) return;
	Kills++;
	if (bHead) Headshots++;
	const int32 Pts = 100 + (bHead ? 50 : 0);
	Score += Pts;
	AddFeed(bHead ? TEXT("Hostile down  -  headshot") : TEXT("Hostile down"), bHead ? FLinearColor(1.f, 0.74f, 0.24f) : FLinearColor(0.96f, 0.97f, 1.f));
	PopScore = (PopLeft > 0.f ? PopScore : 0) + Pts;
	PopLeft = 1.6f;
	if (bHead) Award(TEXT("HEADSHOT"), 0);
	// kills close together
	const float Now = GetWorld()->GetTimeSeconds();
	Chain = Now - LastKill < 4.f ? Chain + 1 : 1;
	LastKill = Now;
	if (Chain == 2) Award(TEXT("DOUBLE KILL"), 50);
	else if (Chain == 3) Award(TEXT("TRIPLE KILL"), 100);
	else if (Chain > 3) Award(TEXT("MULTI KILL"), 150);
	if (Kills == 1) Award(TEXT("FIRST BLOOD"), 50);
	if (Player) { Player->AddAmmo(3); Player->AddTrauma(0.08f); }

	// kill streak: 3 kills earn a UAV, 6 earn an air strike, then the count starts again
	Streak++;
	if (Streak == UavKills) { bUavReady = true; Award(TEXT("UAV READY  -  PRESS 4"), 0); LOSound::Play(this, "target", 1.f, 0.7f); }
	if (Streak >= StrikeKills) { bStrikeReady = true; Streak = 0; Award(TEXT("AIR STRIKE READY  -  PRESS 5"), 0); LOSound::Play(this, "target", 1.2f, 0.7f); }
	const float Roll = FMath::FRand();
	if (Roll < 0.35f && S) SpawnDrop(S->GetActorLocation(), Roll < 0.12f);
}

void ALOGameMode::Award(const FString& Text, int32 Points)
{
	Medals.Insert({ Text, Points, 0.f }, 0);
	if (Medals.Num() > 4) Medals.SetNum(4);
	Score += Points;
	if (Points > 0) { PopScore += Points; PopLeft = 1.6f; }
}

void ALOGameMode::CallUav()
{
	bUavReady = false;
	UavLeft = 25.f;
	Flash(TEXT("UAV ONLINE"), TEXT("All hostiles on the radar for 25 seconds"), 1.6f);
	LOSound::Play(this, "target", 1.f, 0.8f);
}

// Five shells in a line across the place you are looking at, starting short and walking away from you
void ALOGameMode::CallStrike()
{
	FVector At;
	if (!Player || !Player->LookPoint(12000.f, At)) { AddFeed(TEXT("Air strike: aim at the ground"), FLinearColor(1.f, 0.35f, 0.25f)); return; }
	if (FVector::Dist2D(At, Player->FeetPosition()) < 1500.f) { AddFeed(TEXT("Air strike: too close"), FLinearColor(1.f, 0.35f, 0.25f)); return; }
	bStrikeReady = false;
	const FVector Dir = (At - Player->FeetPosition()).GetSafeNormal2D();
	for (int32 i = 0; i < 5; i++)
	{
		FVector P = At + Dir * (i - 1) * 550.f;
		P.Z = GroundZ(P) + 60.f;
		Shells.Add({ 1.8f + i * 0.28f, P });
	}
	Flash(TEXT("AIR STRIKE INBOUND"), TEXT("Stay clear"), 1.6f);
	LOSound::Play(this, "whoosh", 0.7f, 0.8f);
}

void ALOGameMode::TickStreaks(float Dt)
{
	const ALOPlayerController* P = Pc();
	if (P && bUavReady && P->WasInputKeyJustPressed(EKeys::Four)) CallUav();
	if (P && bStrikeReady && P->WasInputKeyJustPressed(EKeys::Five)) CallStrike();
	for (int32 i = Shells.Num() - 1; i >= 0; i--)
	{
		Shells[i].Key -= Dt;
		if (Shells[i].Key > 0.f) continue;
		const FVector At = Shells[i].Value;
		Shells.RemoveAt(i);
		Player->Explode(At);
		if (State != EState::Playing) return;
	}
}

void ALOGameMode::OnPlayerHurt(const FVector& From)
{
	if (!Player) return;
	const FVector D = (From - Player->GetActorLocation()).GetSafeNormal2D();
	const FVector F = Player->GetActorForwardVector().GetSafeNormal2D();
	HurtAngle = FMath::RadiansToDegrees(FMath::Atan2(FVector::CrossProduct(F, D).Z, FVector::DotProduct(F, D)));
	HurtLeft = 1.f;
}

void ALOGameMode::OnPlayerDied()
{
	Streak = 0;
	if (State == EState::Playing) Killed();
}

void ALOGameMode::SpawnDrop(const FVector& At, bool bMedkit)
{
	AActor* A = NewMissionActor(At + FVector(0, 0, 30));
	USceneComponent* R = A->GetRootComponent();
	if (bMedkit)
	{
		LO::AddBox(A, R, FVector::ZeroVector, FVector(50, 35, 30), FLinearColor::White);
		LO::AddBox(A, R, FVector(-18, 0, 0), FVector(2, 28, 8), FLinearColor(0.8f, 0.02f, 0.02f));
		LO::AddBox(A, R, FVector(-18, 0, 0), FVector(2, 8, 24), FLinearColor(0.8f, 0.02f, 0.02f));
	}
	else
	{
		LO::AddBox(A, R, FVector::ZeroVector, FVector(60, 30, 30), FLinearColor(0.06f, 0.08f, 0.03f));
		LO::AddBox(A, R, FVector(0, 0, 16), FVector(50, 20, 4), FLinearColor(1.f, 0.65f, 0.1f));
	}
	Drops.Add({ A, bMedkit, 30.f });
}

void ALOGameMode::TickDrops(float Dt)
{
	for (int32 i = Drops.Num() - 1; i >= 0; i--)
	{
		FDrop& D = Drops[i];
		AActor* A = D.Actor.Get();
		if (!A) { Drops.RemoveAt(i); continue; }
		D.Life -= Dt;
		A->AddActorWorldRotation(FRotator(0, 90.f * Dt, 0));
		if (FVector::Dist2D(Player->FeetPosition(), A->GetActorLocation()) < 160.f)
		{
			if (D.bMedkit) { Player->Heal(50.f); AddFeed(TEXT("Medkit  +50 health"), FLinearColor(0.6f, 1.f, 0.6f)); }
			else { Player->AddAmmo(1); AddFeed(TEXT("Ammo picked up"), FLinearColor(1.f, 0.85f, 0.45f)); }
			LOSound::Play(this, "reload", 1.2f, 0.7f);
			A->Destroy();
			Drops.RemoveAt(i);
			continue;
		}
		if (D.Life <= 0.f) { A->Destroy(); Drops.RemoveAt(i); }
	}
}

void ALOGameMode::MakeZone()
{
	bZone = true;
	ZoneCenter = FreeSpot(Center, 3000.f);
	Center = ZoneCenter;
	AActor* A = NewMissionActor(ZoneCenter);
	const FLinearColor Gold(1.f, 0.62f, 0.12f);
	for (int32 s = 0; s < 40; s++)
	{
		const float Ang = s * 2.f * PI / 40.f;
		LO::AddBox(A, A->GetRootComponent(), FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f) * ZoneRadius + FVector(0, 0, 15),
			FVector(35, 120, 25), Gold, FRotator(0, FMath::RadiansToDegrees(Ang), 0), false);
	}
	LO::AddShape(A, A->GetRootComponent(), LO::Cylinder(), FVector(0, 0, 2500), FVector(40, 40, 5000), Gold, FRotator::ZeroRotator, false);
	UPointLightComponent* L = NewObject<UPointLightComponent>(A);
	L->SetupAttachment(A->GetRootComponent());
	L->SetRelativeLocation(FVector(0, 0, 300));
	L->SetIntensityUnits(ELightUnits::Candelas);
	L->SetIntensity(40.f);
	L->SetAttenuationRadius(1600.f);
	L->SetLightColor(Gold);
	L->RegisterComponent();
	Flash(TEXT("HOLD THE ZONE"), FString::Printf(TEXT("%d seconds inside the gold ring"), FMath::CeilToInt(Mission->Hold)), 2.f);
	LOSound::Play(this, "target", 1.f, 0.8f);
}

bool ALOGameMode::RadarShows(const ALOSoldier* S) const
{
	if (!S || !S->IsAlive() || !Player) return false;
	const float Now = GetWorld()->GetTimeSeconds();
	return UavLeft > 0.f || Now - S->LastShot < 2.f || FVector::Dist2D(S->GetActorLocation(), Player->FeetPosition()) < 2000.f;
}

// ------------------------------------------------------------------------------------------------ per frame
void ALOGameMode::Tick(float Dt)
{
	Super::Tick(Dt);
	for (int32 i = Feed.Num() - 1; i >= 0; i--) { Feed[i].Age += Dt; if (Feed[i].Age > 4.f) Feed.RemoveAt(i); }
	for (int32 i = Medals.Num() - 1; i >= 0; i--) { Medals[i].Age += Dt; if (Medals[i].Age > 2.6f) Medals.RemoveAt(i); }
	FlashLeft -= Dt; HitMarker -= Dt; HurtLeft -= Dt; PopLeft -= Dt;
	ALOPlayerController* P = Pc();

	if (State == EState::Loading)
	{
		LoadDelay -= Dt;
		if (!bBuilt && LoadDelay <= 0.f) BuildCampus();
	}
	if (State == EState::Loading || State == EState::Menu || State == EState::Briefing)
	{
		if (MenuCam)
		{
			const float A = GetWorld()->GetRealTimeSeconds() * 0.04f;
			const FVector C(0, 0, Campus ? Campus->GroundZ(FVector::ZeroVector) + 1000.f : 1000.f);
			const FVector Eye = C + FVector(FMath::Cos(A) * 26000.f, FMath::Sin(A) * 26000.f, 12000.f);
			MenuCam->SetActorLocationAndRotation(Eye, (C - Eye).Rotation());
			if (P && P->GetViewTarget() != MenuCam) P->SetViewTarget(MenuCam);
		}
		TickPreview();
		if (State == EState::Briefing) { BriefLeft -= Dt; if (BriefLeft <= 0.f) StartMission(); }
		return;
	}

	// pause key (the world is never engine-paused now, so "just pressed" is reliable); ignore repeats within 0.25 s
	static double LastPauseToggle = 0.0;
	const bool bPauseKey = P && (P->WasInputKeyJustPressed(EKeys::P) || P->WasInputKeyJustPressed(EKeys::Escape) || P->WasInputKeyJustPressed(EKeys::Gamepad_Special_Right));
	if (bPauseKey && FPlatformTime::Seconds() - LastPauseToggle > 0.25 && (State == EState::Playing || State == EState::Paused))
	{
		LastPauseToggle = FPlatformTime::Seconds();
		TogglePause();
	}
	// the world must never stay engine-paused while playing (that froze movement)
	if (State == EState::Playing && GetWorld()->IsPaused())
	{
		if (P) P->SetPause(false);
		if (AWorldSettings* Ws = GetWorldSettings()) Ws->SetPauserPlayerState(nullptr);
	}
	if (State != EState::Playing || !Player || !Mission) return;

	Elapsed += Dt;
	UavLeft -= Dt;
	TickStreaks(Dt);
	if (State != EState::Playing) return;   // caught in your own air strike
	TickDrops(Dt);
	Campus->FlowTo(Player->FeetPosition());
	Soldiers.RemoveAll([](const TObjectPtr<ALOSoldier>& S) { return !IsValid(S); });
	int32 Alive = 0;
	for (ALOSoldier* S : Soldiers) if (S->IsAlive()) Alive++;

	if (Wave < Mission->Waves.Num() || Alive > 0)
	{
		if (Alive == 0)
		{
			WaveBreak -= Dt;
			Hint = Wave == 0 ? FString() : FString::Printf(TEXT("Wave cleared. Next wave in %d"), FMath::CeilToInt(WaveBreak));
			if (WaveBreak <= 0.f) { SpawnWave(); WaveBreak = 5.f; Hint.Empty(); }
		}
		Objective = FString::Printf(TEXT("Wave %d of %d,  %d %s left"), FMath::Max(1, Wave), Mission->Waves.Num(), Alive, Alive == 1 ? TEXT("hostile") : TEXT("hostiles"));
	}
	else if (Mission->Hold > 0.f && HoldLeft > 0.f)
	{
		if (!bZone) MakeZone();
		const bool bHolding = FVector::Dist2D(Player->FeetPosition(), ZoneCenter) < ZoneRadius;
		if (bHolding) HoldLeft -= Dt;
		if (Alive < 3 && FMath::FRand() < Dt * 0.6f) SpawnReinforcement();   // reinforcements keep coming
		Objective = bHolding ? FString::Printf(TEXT("Hold the zone,  %d s"), FMath::CeilToInt(HoldLeft)) : FString(TEXT("Get to the zone (gold ring)"));
		Hint = bHolding ? FString() : FString(TEXT("Move into the gold ring to hold it"));
	}
	else { Complete(); return; }

	ScoreLine = FString::Printf(TEXT("Score %d     Kills %d     %s"), Score, Kills, *FormatTime(Elapsed));
	if (P && (P->WasInputKeyJustPressed(EKeys::M) || P->WasInputKeyJustPressed(EKeys::Tab) || P->WasInputKeyJustPressed(EKeys::Gamepad_Special_Left))) bMapOpen = !bMapOpen;
	if (P && P->WasInputKeyJustPressed(EKeys::N) && Campus && Campus->Landmarks.Num() > 0)
	{
		int32 Idx = 0;
		for (int32 i = 0; i < Campus->Landmarks.Num(); i++) if (Campus->Landmarks[i].Key == TargetKey) Idx = i + 1;
		TargetKey = Campus->Landmarks[Idx % Campus->Landmarks.Num()].Key;
		AddFeed(TEXT("Marker: ") + Campus->Landmarks[Idx % Campus->Landmarks.Num()].Label, FLinearColor(1.f, 0.85f, 0.4f));
	}
}

void ALOGameMode::Complete()
{
	State = EState::Done;
	Player->bControl = false;
	const int32 Accuracy = Player->ShotsFired > 0 ? FMath::RoundToInt(100.f * Player->ShotsHit / Player->ShotsFired) : 0;
	const int32 Bonus = FMath::RoundToInt(Player->Health * 5.f) + Accuracy * 10;
	Score += Bonus;
	SetBest(Mission->Id, Score);
	AddXp(Score);
	const bool bLast = Mission->Id >= Missions().Num();
	SetUnlocked(FMath::Max(Unlocked(), Mission->Id + 1));
	LOSound::Play(this, "win");
	if (ALOPlayerController* P = Pc()) P->SetMenuMode(true);
	bMapOpen = false;
	Card.Reset();
	Card.Kicker = FString::Printf(TEXT("MISSION %d COMPLETE"), Mission->Id);
	Card.Title = Mission->Name;
	Card.Stats.Add({ TEXT("Kills"), FString::FromInt(Kills) });
	Card.Stats.Add({ TEXT("Headshots"), FString::FromInt(Headshots) });
	Card.Stats.Add({ TEXT("Accuracy"), FString::Printf(TEXT("%d%%"), Accuracy) });
	Card.Stats.Add({ TEXT("Time"), FormatTime(Elapsed) });
	Card.Stats.Add({ TEXT("Health and accuracy bonus"), FString::Printf(TEXT("+%d"), Bonus) });
	Card.TotalLabel = TEXT("Score");
	Card.TotalValue = FString::FromInt(Score);
	if (!bLast) Card.Buttons.Add({ FString::Printf(TEXT("Mission %d: %s"), Mission->Id + 1, Missions()[Mission->Id].Name), TEXT("next"), true, true, TEXT("T_LOIcPlay") });
	else Card.Note = TEXT("Every mission complete. Legon is secure.");
	Card.Buttons.Add({ TEXT("Replay"), TEXT("replay"), false, true, TEXT("T_LOIcRestart") });
	Card.Buttons.Add({ TEXT("Menu"), TEXT("menu"), false, true, TEXT("T_LOIcBack") });
}

void ALOGameMode::Killed()
{
	State = EState::Done;
	AddXp(Score);
	LOSound::Play(this, "lose");
	Flash(TEXT("KILLED IN ACTION"), TEXT(""), 1.6f);
	if (ALOPlayerController* P = Pc()) P->SetMenuMode(true);
	bMapOpen = false;
	Card.Reset();
	Card.Kicker = FString::Printf(TEXT("MISSION %d FAILED"), Mission->Id);
	Card.Title = TEXT("Killed in action");
	Card.Stats.Add({ TEXT("Wave reached"), FString::Printf(TEXT("%d / %d"), Wave, Mission->Waves.Num()) });
	Card.Stats.Add({ TEXT("Kills"), FString::FromInt(Kills) });
	Card.Stats.Add({ TEXT("Headshots"), FString::FromInt(Headshots) });
	Card.TotalLabel = TEXT("Score");
	Card.TotalValue = FString::FromInt(Score);
	Card.Buttons.Add({ TEXT("Retry"), TEXT("retry"), true, true, TEXT("T_LOIcRestart") });
	Card.Buttons.Add({ TEXT("Menu"), TEXT("menu"), false, true, TEXT("T_LOIcBack") });
}

void ALOGameMode::ShowPaused()
{
	Card.Reset();
	Card.Kicker = FString::Printf(TEXT("MISSION %d"), Mission->Id);
	Card.Title = TEXT("Paused");
	Card.Buttons.Add({ TEXT("Resume"), TEXT("resume"), true, true, TEXT("T_LOIcPlay") });
	Card.Buttons.Add({ TEXT("Restart mission"), TEXT("restart"), false, true, TEXT("T_LOIcRestart") });
	Card.Buttons.Add({ TEXT("Aim"), TEXT("aimset"), false, true, TEXT("T_LOIcAim") });
	Card.Buttons.Add({ TEXT("Quit to menu"), TEXT("menu"), false, true, TEXT("T_LOIcQuit") });
	const UGameUserSettings* S = UGameUserSettings::GetGameUserSettings();
	Card.Rows.Add({ TEXT("Graphics"), TEXT("quality"), S ? S->GetOverallScalabilityLevel() : -1, { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic") } });
	Card.bRowsLast = true;
}

void ALOGameMode::TogglePause()
{
	ALOPlayerController* P = Pc();
	if (State == EState::Playing)
	{
		State = EState::Paused;
		// pause by slowing time to almost nothing: the menu keeps working and nothing can get stuck paused
		UGameplayStatics::SetGlobalTimeDilation(this, 0.0001f);
		if (Player) Player->bControl = false;
		if (P) P->SetMenuMode(true);
		ShowPaused();
	}
	else if (State == EState::Paused)
	{
		State = EState::Playing;
		UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
		if (Player && Player->IsAlive()) Player->bControl = true;
		if (P) { P->SetPause(false); P->SetMenuMode(false); }
		Card.bOpen = false;
	}
}

void ALOGameMode::EndMission()
{
	UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	if (ALOPlayerController* P = Pc())
	{
		P->SetPause(false);
		if (P->GetPawn()) P->UnPossess();
		if (MenuCam) P->SetViewTarget(MenuCam);
	}
	for (ALOSoldier* S : Soldiers) if (IsValid(S)) S->Destroy();
	Soldiers.Empty();
	for (AActor* A : MissionActors) if (IsValid(A)) A->Destroy();
	MissionActors.Empty();
	Drops.Empty();
	if (IsValid(Player)) Player->Destroy();
	Player = nullptr;
	bZone = false;
	bMapOpen = false;
	Hint.Empty();
	Objective.Empty();
	FlashLeft = 0.f;
}

void ALOGameMode::Flash(const FString& Title, const FString& Sub, float Seconds)
{
	FlashTitle = Title; FlashSub = Sub; FlashLeft = Seconds;
}

void ALOGameMode::AddFeed(const FString& Text, const FLinearColor& Color)
{
	Feed.Insert({ Text, Color, 0.f }, 0);
	if (Feed.Num() > 5) Feed.SetNum(5);
}

// ------------------------------------------------------------------------------------------------ placement
float ALOGameMode::GroundZ(const FVector& P) const
{
	const float Terrain = Campus->GroundZ(P);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByObjectType(Hit, FVector(P.X, P.Y, Terrain + 12000.f), FVector(P.X, P.Y, Terrain - 2000.f), FCollisionObjectQueryParams(ECC_WorldStatic)))
		return Hit.ImpactPoint.Z;
	return Terrain;
}

bool ALOGameMode::SpotClear(FVector& P) const
{
	if (Campus->InsideBuildingUE(P)) return false;
	const float Terrain = Campus->GroundZ(P);
	const float HitZ = GroundZ(P);
	if (HitZ > Terrain + 80.f) return false;   // on a roof or a wall top
	P.Z = HitZ;
	FCollisionQueryParams Q;
	return !GetWorld()->OverlapAnyTestByObjectType(P + FVector(0, 0, 180), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic),
		FCollisionShape::MakeCapsule(60.f, 70.f), Q);
}

FVector ALOGameMode::FreeSpot(const FVector& Wish, float MaxR) const
{
	for (float R = 0.f; R <= MaxR; R += 150.f)
	{
		const int32 N = FMath::Max(1, FMath::RoundToInt(R / 100.f * 3.f));
		for (int32 i = 0; i < N; i++)
		{
			const float A = i * 2.f * PI / N;
			FVector P = Wish + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * R;
			if (SpotClear(P)) return P;
		}
	}
	FVector P = Wish;
	P.Z = GroundZ(P);
	return P;
}

// ------------------------------------------------------------------------------------------------ progress
int32 ALOGameMode::Unlocked()
{
	int32 V = 1;
	GConfig->GetInt(TEXT("LegonOps"), TEXT("Unlocked"), V, GGameUserSettingsIni);
	return FMath::Max(1, V);
}

void ALOGameMode::SetUnlocked(int32 V)
{
	GConfig->SetInt(TEXT("LegonOps"), TEXT("Unlocked"), V, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

int32 ALOGameMode::Xp()
{
	int32 V = 0;
	GConfig->GetInt(TEXT("LegonOps"), TEXT("Xp"), V, GGameUserSettingsIni);
	return FMath::Max(0, V);
}

void ALOGameMode::AddXp(int32 Points)
{
	GConfig->SetInt(TEXT("LegonOps"), TEXT("Xp"), Xp() + FMath::Max(0, Points), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

int32 ALOGameMode::Best(int32 Id)
{
	int32 V = 0;
	GConfig->GetInt(TEXT("LegonOps"), *FString::Printf(TEXT("Best%d"), Id), V, GGameUserSettingsIni);
	return V;
}

void ALOGameMode::SetBest(int32 Id, int32 S)
{
	if (S <= Best(Id)) return;
	GConfig->SetInt(TEXT("LegonOps"), *FString::Printf(TEXT("Best%d"), Id), S, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

FString ALOGameMode::FormatTime(float T)
{
	const int32 S = FMath::FloorToInt(T);
	return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
}
