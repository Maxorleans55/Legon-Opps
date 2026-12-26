#include "LOHUD.h"
#include "LOCampus.h"
#include "LOCommon.h"
#include "LOGameMode.h"
#include "LOPlayer.h"
#include "LOSoldier.h"
#include "LOSound.h"
#include "LOStudents.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Widgets/SWindow.h"
#include "Misc/Paths.h"
#include "RenderUtils.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

namespace
{
	// University of Ghana navy and gold (canvas colours are shown as they are, not as light)
	const FLinearColor Navy(0.012f, 0.028f, 0.085f), NavyUp(0.030f, 0.065f, 0.180f);
	const FLinearColor Gold(0.88f, 0.58f, 0.10f), GoldUp(1.f, 0.74f, 0.24f);
	const FLinearColor White(0.96f, 0.97f, 1.f), Soft(0.62f, 0.69f, 0.82f), Quiet(0.36f, 0.43f, 0.57f);
	// T_LOCampus: the picture's centre and half its width in metres (printed by make_ui_kit.py)
	const FVector2D MapMid(-258.0, -131.0);   // east, north
	constexpr double MapHalf = 1597.0;
	FVector2D MapUv(double X, double Z) { return FVector2D(0.5 + (X - MapMid.X) / (2.0 * MapHalf), 0.5 - (Z - MapMid.Y) / (2.0 * MapHalf)); }
	const FLinearColor Rim0(0.42f, 0.56f, 0.95f, 0.20f), Raise(0.040f, 0.078f, 0.205f, 0.82f);   // a panel's edge; a lighter surface on top of navy
	const FLinearColor Red(0.90f, 0.08f, 0.05f), Ink(0.010f, 0.016f, 0.045f);

	FLinearColor Fade(const FLinearColor& C, float A) { return FLinearColor(C.R, C.G, C.B, C.A * FMath::Clamp(A, 0.f, 1.f)); }
	float EaseOut(float T) { T = 1.f - FMath::Clamp(T, 0.f, 1.f); return 1.f - T * T * T; }
	/** Compass bearing in degrees (0 is north, +X) from A to B */
	float Bearing(const FVector& A, const FVector& B) { return FMath::RadiansToDegrees(FMath::Atan2(float(B.Y - A.Y), float(B.X - A.X))); }
}

// ------------------------------------------------------------------------------------------------ drawing helpers
float ALOHUD::Ui() const { return Canvas ? FMath::Clamp(Canvas->ClipY / 760.f, 0.6f, 2.6f) : 1.f; }

FSlateFontInfo ALOHUD::Font(float Px, bool bBold)
{
	TSharedPtr<const FCompositeFont>& F = Fonts[bBold ? 1 : 0];
	const float Size = FMath::Max(6.f, Px * Ui() * 0.75f);
	if (!F.IsValid())
	{
		const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("LegonOps/Fonts"), bBold ? TEXT("BarlowCondensed_700Bold.ttf") : TEXT("BarlowCondensed_500Medium.ttf"));
		if (!FPaths::FileExists(Path)) return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size * 0.85f);
		F = MakeShared<FStandaloneCompositeFont>(NAME_None, Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
	}
	FSlateFontInfo Info(F, Size);
	Info.LetterSpacing = FMath::RoundToInt32(Spacing + (Px >= 40.f ? -14.f : 0.f));   // big type sits tighter
	return Info;
}

FVector2D ALOHUD::Measure(const FString& S, float Px, bool bBold)
{
	return FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(S, Font(Px, bBold)));
}

void ALOHUD::Text(const FString& S, float X, float Y, float Px, const FLinearColor& Color, bool bBold, EAlign Align)
{
	if (S.IsEmpty() || Color.A <= 0.01f) return;
	if (Align != EAlign::Left) X -= Measure(S, Px, bBold).X * (Align == EAlign::Centre ? 0.5f : 1.f);
	if (!Carrier)
	{
		Carrier = NewObject<UFont>(this);
		Carrier->FontCacheType = EFontCacheType::Runtime;
	}
	FCanvasTextItem Item(FVector2D(FMath::RoundToFloat(X), FMath::RoundToFloat(Y)), FText::FromString(S), Carrier.Get(), Color);
	Item.SlateFontInfo = Font(Px, bBold);
	if (Color.GetLuminance() > 0.1f) Item.EnableShadow(FLinearColor(0, 0, 0, 0.45f * Color.A), FVector2D(0.f, FMath::Max(1.f, Ui())));
	Canvas->DrawItem(Item);
}

void ALOHUD::Poly(const TArray<FVector2D>& P, const FLinearColor& Color)
{
	TArray<FCanvasUVTri> Tris;
	for (int32 i = 1; i + 1 < P.Num(); i++)
	{
		FCanvasUVTri T;
		T.V0_Pos = P[0]; T.V1_Pos = P[i]; T.V2_Pos = P[i + 1];
		T.V0_Color = T.V1_Color = T.V2_Color = Color;
		Tris.Add(T);
	}
	FCanvasTriangleItem Item(Tris, GWhiteTexture);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

UTexture2D* ALOHUD::Find(const TCHAR* Name)
{
	TObjectPtr<UTexture2D>* Found = Pictures.Find(Name);
	if (!Found) Found = &Pictures.Add(Name, LO::Picture(Name));
	return Found->Get();
}

UTexture2D* ALOHUD::Sheet() { return Find(TEXT("T_LOKit")); }

bool ALOHUD::Tile(float U, float V, float Tw, float Th, float X, float Y, float W, float H, const FLinearColor& Color)
{
	UTexture2D* T = Sheet();
	if (!T || !T->GetResource()) return false;
	if (Color.A <= 0.003f || W <= 0.f || H <= 0.f) return true;
	constexpr float K = 1.f / 1024.f;
	FCanvasTileItem Item(FVector2D(X, Y), T->GetResource(), FVector2D(W, H), FVector2D(U * K, V * K), FVector2D((U + Tw) * K, (V + Th) * K), Color);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
	return true;
}

bool ALOHUD::Nine(float U, float V, float Side, float Tc, float X, float Y, float W, float H, float Corner, const FLinearColor& Color)
{
	if (!Sheet()) return false;
	const float C = FMath::Min3(Corner, W * 0.5f, H * 0.5f);
	const float Sx[4] = { X, X + C, X + W - C, X + W }, Sy[4] = { Y, Y + C, Y + H - C, Y + H }, T[4] = { 0.f, Tc, Side - Tc, Side };
	for (int32 j = 0; j < 3; j++)
		for (int32 i = 0; i < 3; i++)
			Tile(U + T[i], V + T[j], T[i + 1] - T[i], T[j + 1] - T[j], Sx[i], Sy[j], Sx[i + 1] - Sx[i], Sy[j + 1] - Sy[j], Color);
	return true;
}

void ALOHUD::Box(float X, float Y, float W, float H, const FLinearColor& Color)
{
	if (!Tile(576, 448, 32, 32, X, Y, W, H, Color)) DrawRect(Color, X, Y, W, H);
}

void ALOHUD::Cut(float X, float Y, float W, float H, float K, const FLinearColor& Color)
{
	if (!Nine(16, 16, 256, 64, X, Y, W, H, K * 1.6f, Color))
		Poly({ { X + K, Y }, { X + W, Y }, { X + W, Y + H - K }, { X + W - K, Y + H }, { X, Y + H }, { X, Y + K } }, Color);
}

void ALOHUD::Panel(float X, float Y, float W, float H, float K, float A, const FLinearColor& Fill, const FLinearColor& Rim)
{
	const float C = K * 1.6f;
	Nine(16, 288, 384, 128, X - C, Y - C + 3.f * Ui(), W + 2.f * C, H + 2.f * C, 2.f * C, FLinearColor(0, 0, 0, 0.42f * A));
	Cut(X, Y, W, H, K, Fade(Fill, A));
	Nine(560, 16, 256, 64, X, Y, W, H, C, FLinearColor(0.45f, 0.62f, 1.f, 0.075f * A));
	Nine(288, 16, 256, 64, X, Y, W, H, C, Fade(Rim, A));
}

void ALOHUD::Panel(float X, float Y, float W, float H, float K, float A) { Panel(X, Y, W, H, K, A, Fade(Navy, 0.90f), Rim0); }

void ALOHUD::Caps(const FString& S, float X, float Y, float Px, const FLinearColor& Color, EAlign Align)
{
	Spacing = 70.f;
	Text(S.ToUpper(), X, Y, Px, Color, true, Align);
	Spacing = 0.f;
}

float ALOHUD::KeyWidth(const FString& S, float H) { return FMath::Max(H, Measure(S, H / Ui() * 0.68f, true).X + H * 0.62f); }

float ALOHUD::Key(const FString& S, float X, float Y, float H, float A, bool bDark)
{
	const float W = KeyWidth(S, H), Px = H / Ui() * 0.68f;
	Nine(832, 16, 128, 44, X, Y, W, H, H * 0.34f, Fade(bDark ? Ink : FLinearColor(0.085f, 0.145f, 0.33f), 0.95f * A));
	Nine(832, 160, 128, 44, X, Y, W, H, H * 0.34f, bDark ? Fade(Ink, A) : FLinearColor(0.55f, 0.68f, 1.f, 0.42f * A));
	Text(S, X + W * 0.5f, Y + (H - Measure(S, Px, true).Y) * 0.5f, Px, Fade(bDark ? GoldUp : White, A), true, EAlign::Centre);
	return W;
}

TArray<FString> ALOHUD::Wrap(const FString& S, float Px, float Width, bool bBold)
{
	TArray<FString> Words, Out;
	S.ParseIntoArray(Words, TEXT(" "));
	FString Now;
	for (const FString& Word : Words)
	{
		const FString Next = Now.IsEmpty() ? Word : Now + TEXT(" ") + Word;
		if (!Now.IsEmpty() && Measure(Next, Px, bBold).X > Width) { Out.Add(Now); Now = Word; } else Now = Next;
	}
	if (!Now.IsEmpty()) Out.Add(Now);
	return Out;
}

void ALOHUD::Quad(const FVector2D& Mid, const FVector2D& Ax, const FVector2D& Ay, float U, float V, float Tw, float Th, const FLinearColor& Color)
{
	UTexture2D* T = Sheet();
	if (!T || !T->GetResource()) return;
	constexpr float K = 1.f / 1024.f;
	const FVector2D P[4] = { Mid - Ax - Ay, Mid + Ax - Ay, Mid + Ax + Ay, Mid - Ax + Ay };
	const FVector2D Q[4] = { { U * K, V * K }, { (U + Tw) * K, V * K }, { (U + Tw) * K, (V + Th) * K }, { U * K, (V + Th) * K } };
	TArray<FCanvasUVTri> Tris;
	for (int32 i = 1; i < 3; i++)
	{
		FCanvasUVTri R;
		R.V0_Pos = P[0]; R.V1_Pos = P[i]; R.V2_Pos = P[i + 1];
		R.V0_UV = Q[0]; R.V1_UV = Q[i]; R.V2_UV = Q[i + 1];
		R.V0_Color = R.V1_Color = R.V2_Color = Color;
		Tris.Add(R);
	}
	FCanvasTriangleItem Item(Tris, T->GetResource());
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void ALOHUD::Stroke(const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thick)
{
	if (!Sheet()) { DrawLine(A.X, A.Y, B.X, B.Y, Color, Thick); return; }
	const FVector2D D = (B - A).GetSafeNormal();
	Quad((A + B) * 0.5f, (B - A) * 0.5f + D * Thick * 0.25f, FVector2D(-D.Y, D.X) * (Thick * 0.5f + 1.f), 864, 304, 64, 64, Color);
}

void ALOHUD::Diamond(float X, float Y, float R, const FLinearColor& Color)
{
	if (!Tile(704, 288, 128, 128, X - R, Y - R, R * 2.f, R * 2.f, Color)) Poly({ { X, Y - R }, { X + R, Y }, { X, Y + R }, { X - R, Y } }, Color);
}
void ALOHUD::Disc(float X, float Y, float R, const FLinearColor& Color) { Tile(416, 288, 128, 128, X - R, Y - R, R * 2.f, R * 2.f, Color); }
void ALOHUD::Ring(float X, float Y, float R, const FLinearColor& Color) { Tile(560, 288, 128, 128, X - R, Y - R, R * 2.f, R * 2.f, Color); }

void ALOHUD::Framed(const TCHAR* Name, float X, float Y, float W, float H, float K, const FLinearColor& Tint)
{
	UTexture2D* T = Find(Name);
	if (!T || !T->GetResource()) { Cut(X, Y, W, H, K, Fade(NavyUp, Tint.A)); return; }
	const float Tr = float(T->GetSizeX()) / T->GetSizeY(), Fr = W / H;
	const FVector2D Sc(FMath::Min(1.f, Fr / Tr), FMath::Min(1.f, Tr / Fr));
	const FVector2D P[6] = { { X + K, Y }, { X + W, Y }, { X + W, Y + H - K }, { X + W - K, Y + H }, { X, Y + H }, { X, Y + K } };
	auto At = [&](const FVector2D& V) { return FVector2D(0.5f + ((V.X - X) / W - 0.5f) * Sc.X, 0.5f + ((V.Y - Y) / H - 0.5f) * Sc.Y); };
	const TArray<FVector2D> Pts(P, 6);
	TArray<FVector2D> Uv;
	for (const FVector2D& V : Pts) Uv.Add(At(V));
	Fan(T, Pts, Uv, Tint);
}

void ALOHUD::Fan(UTexture2D* T, const TArray<FVector2D>& P, const TArray<FVector2D>& Uv, const FLinearColor& Tint)
{
	TArray<FCanvasUVTri> Tris;
	for (int32 i = 1; i + 1 < P.Num(); i++)
	{
		FCanvasUVTri R;
		R.V0_Pos = P[0]; R.V1_Pos = P[i]; R.V2_Pos = P[i + 1];
		R.V0_UV = Uv[0]; R.V1_UV = Uv[i]; R.V2_UV = Uv[i + 1];
		R.V0_Color = R.V1_Color = R.V2_Color = Tint;
		Tris.Add(R);
	}
	FCanvasTriangleItem Item(Tris, T->GetResource());
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void ALOHUD::Picture(const TCHAR* Name, float X, float Y, float W, float H, const FLinearColor& Tint, bool bFlip)
{
	if (UTexture2D* T = Find(Name)) DrawTexture(T, X, Y, W, H, bFlip ? 1.f : 0.f, 0.f, bFlip ? -1.f : 1.f, 1.f, Tint, BLEND_Translucent);
}

// The mouse button as Windows sees it. The editor's notices (and their invisible remains) can lie over the lower right
// of the game and swallow a click there, which is just where the Play button is.
#if PLATFORM_WINDOWS
extern "C" __declspec(dllimport) short __stdcall GetAsyncKeyState(int);
#endif
static bool SystemClick(const UWorld* World)
{
#if PLATFORM_WINDOWS
	const int32 Button = GetAsyncKeyState(0x01);   // read every frame: the lowest bit means "pressed since the last time"
	FSlateApplication& App = FSlateApplication::Get();
	if (!(Button & 0x8001) || !App.IsActive() || !World || !World->GetGameViewport()) return false;
	const FWidgetPath Under = App.LocateWindowUnderMouse(App.GetCursorPos(), App.GetInteractiveTopLevelWindows(), true);
	// another real window in front of the game keeps its clicks
	return !Under.IsValid() || !Under.GetWindow()->IsRegularWindow() || Under.GetWindow() == World->GetGameViewport()->GetWindow();
#else
	return false;
#endif
}

// ------------------------------------------------------------------------------------------------ frame
void ALOHUD::DrawHUD()
{
	Super::DrawHUD();
	ALOGameMode* G = GetWorld() ? GetWorld()->GetAuthGameMode<ALOGameMode>() : nullptr;
	if (!G || !Canvas) return;
	// real time, so menus still move while the game is paused (pause slows game time to almost nothing)
	const double Now = FPlatformTime::Seconds();
	RealDt = LastReal > 0.0 ? FMath::Clamp(float(Now - LastReal), 0.f, 0.1f) : 0.016f;
	LastReal = Now;
	if (RealDt > 0.f) FpsSmooth = FMath::Lerp(FpsSmooth, 1.f / RealDt, 0.05f);
	SpinT += RealDt;
	const float S = Ui(), Cw = Canvas->ClipX, Ch = Canvas->ClipY;

	if (G->State == ALOGameMode::EState::Playing && G->Player) DrawPlay(G);

	Clickable.Reset();
	if (G->Card.bOpen)
	{
		if (CardSerial != G->Card.Serial) { CardSerial = G->Card.Serial; CardAge = 0.f; Hover.Reset(); }
		CardAge += RealDt;
		HoverNow = NAME_None;
		if (G->Card.bLobby) DrawLobby(G); else if (G->Card.bMissions) DrawMissions(G); else if (G->Card.bStudents) DrawStudents(G); else DrawCard(G);
		if (HoverNow != HoverWas)
		{
			HoverWas = HoverNow;
			if (!HoverNow.IsNone()) LOSound::Play(this, "click", 1.7f, 0.12f);
		}
	}
	// a left click on a menu button. The button state comes from the window system as well as from the game, so the
	// first click counts even when the game view does not have the keyboard focus yet
	APlayerController* Pc = GetOwningPlayerController();
	const bool bMouse = FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton) || (Pc && Pc->IsInputKeyDown(EKeys::LeftMouseButton)) || SystemClick(GetWorld());
	// any sign of a click counts once: the press, the button seen going down, or (for a press that was missed) its release
	SinceClick += RealDt;
	const bool bClick = (bMouse && !bMouseWas) || (Pc && Pc->WasInputKeyJustPressed(EKeys::LeftMouseButton))
		|| (Pc && SinceClick > 0.5f && Pc->WasInputKeyJustReleased(EKeys::LeftMouseButton));
	bMouseWas = bMouse;
	if (!HoverNow.IsNone()) { HoverLast = HoverNow; HoverAge = 0.f; } else HoverAge += RealDt;
	if (Pc && Clickable.Num() > 0 && bClick && CardAge > 0.15f)
	{
		// the button under the mouse; while the game takes hold of the mouse its position can be missing for a frame
		const FName Id = HoverAge < 0.2f ? HoverLast : NAME_None;
		SinceClick = 0.f;
		HoverLast = NAME_None;
		if (!Id.IsNone()) G->OnButton(Id);
	}
	// Enter (or A on a gamepad) presses the gold button
	else if (Pc && G->Card.bOpen && CardAge > 0.15f && (Pc->WasInputKeyJustPressed(EKeys::Enter) || Pc->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom)))
	{
		FName Go;
		for (const FLOButton& B : G->Card.Buttons) if (B.bPrimary && B.bEnabled) { Go = B.Id; break; }
		if (!Go.IsNone()) G->OnButton(Go);
	}

	// banner: a navy band that opens from the middle
	if (G->FlashLeft > 0.f && G->State != ALOGameMode::EState::Menu)
	{
		const float A = FMath::Clamp(G->FlashLeft * 3.f, 0.f, 1.f);
		const float Y = Ch * 0.25f, W = Cw * 0.5f * EaseOut(A);
		Picture(TEXT("T_LOFade"), Cw * 0.5f, Y, W, 92.f * S, Fade(Navy, 0.8f * A));
		Picture(TEXT("T_LOFade"), Cw * 0.5f - W, Y, W, 92.f * S, Fade(Navy, 0.8f * A), true);
		Box(Cw * 0.5f - W * 0.35f, Y, W * 0.7f, 2.f * S, Fade(Gold, A));
		Text(G->FlashTitle, Cw * 0.5f, Y + 8.f * S, 46.f, Fade(GoldUp, A), true, EAlign::Centre);
		Text(G->FlashSub, Cw * 0.5f, Y + 58.f * S, 22.f, Fade(White, A), false, EAlign::Centre);
	}
	Text(FString::Printf(TEXT("%d FPS"), FMath::RoundToInt(FpsSmooth)), Cw - 12.f * S, 4.f * S, 14.f, Fade(Soft, 0.55f), false, EAlign::Right);
}

// ------------------------------------------------------------------------------------------------ menus
float ALOHUD::Touch(FName Id, float X, float Y, float W, float H, bool bEnabled, bool& bDown)
{
	float Mx = -1.f, My = -1.f;
	if (APlayerController* P = GetOwningPlayerController()) P->GetMousePosition(Mx, My);
	const bool bOver = bEnabled && Mx >= X && Mx <= X + W && My >= Y && My <= Y + H;
	float& Hv = Hover.FindOrAdd(Id);
	Hv = FMath::FInterpConstantTo(Hv, bOver ? 1.f : 0.f, RealDt, 8.f);
	if (bOver) HoverNow = Id;
	bDown = bOver && bMouseWas;
	if (bEnabled) Clickable.Add(TPair<FBox2D, FName>(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), Id));
	return EaseOut(Hv);
}

// Four looks for every button: resting (quiet), under the mouse (lighter, gold edge and glow), pressed (sinks), off (faint).
// Gold as a fill is kept for the one thing to press next.
void ALOHUD::Button(const FLOButton& B, float X, float Y, float W, float H, float Px, float A)
{
	const float S = Ui(), K = 10.f * S;
	bool bDown = false;
	const float E = Touch(B.Id, X, Y, W, H, B.bEnabled, bDown);
	if (bDown) { X += 1.5f * S; Y += 1.5f * S; W -= 3.f * S; H -= 3.f * S; }
	const float C = K * 1.6f, Glow = B.bPrimary ? 0.16f + 0.30f * E : 0.24f * E;
	Nine(16, 288, 384, 128, X - C, Y - C, W + 2.f * C, H + 2.f * C, 2.f * C, FLinearColor(1.f, 0.66f, 0.16f, Glow * A));
	if (B.bPrimary)
	{
		Cut(X, Y, W, H, K, Fade(FMath::Lerp(Gold, GoldUp, bDown ? 0.f : 0.25f + 0.75f * E), A));
		Nine(560, 16, 256, 64, X, Y, W, H, C, FLinearColor(1.f, 0.95f, 0.75f, 0.42f * A));
		Nine(288, 16, 256, 64, X, Y, W, H, C, FLinearColor(1.f, 0.92f, 0.62f, 0.75f * A));
	}
	else Panel(X, Y, W, H, K, A * (B.bEnabled ? 1.f : 0.45f), FMath::Lerp(Raise, FLinearColor(0.075f, 0.150f, 0.36f, 0.95f), bDown ? 0.4f : E), FMath::Lerp(Rim0, Fade(GoldUp, 0.9f), E));
	const FLinearColor Tc = !B.bEnabled ? Quiet : B.bPrimary ? Ink : FMath::Lerp(FLinearColor(0.84f, 0.88f, 0.97f), White, E);
	const float Ic = Px * 0.98f * S;   // icons as tall as the line of text
	float Tx = X + 18.f * S;
	if (B.Icon) { Picture(B.Icon, Tx, Y + (H - Ic) * 0.5f, Ic, Ic, Fade(B.bPrimary ? Ink : FMath::Lerp(Soft, GoldUp, E), A)); Tx += Ic + 13.f * S; }
	Text(B.Label, Tx, Y + (H - Measure(B.Label, Px, true).Y) * 0.5f, Px, Fade(Tc, A), true);
}

// A setting on one line: what it is on the left, every choice on the right with the current one lit
void ALOHUD::Setting(const FLORow& R, float X, float Y, float W, float H, float A)
{
	const float S = Ui(), Ch = 36.f * S, Cy = Y + (H - Ch) * 0.5f;
	Box(X, Y + H - 1.f, W, 1.f, FLinearColor(0.45f, 0.6f, 1.f, 0.12f * A));
	Text(R.Label, X, Y + (H - Measure(R.Label, 22.f, false).Y) * 0.5f, 22.f, Fade(White, 0.92f * A));
	bool bDown = false;
	if (R.Steps > 0)
	{
		const float Tw = 236.f * S, X0 = X + W - Tw - 40.f * S, Cell = Tw / R.Steps, My = Y + H * 0.5f;
		for (int32 i = 1; i <= R.Steps; i++)
		{
			const float E = Touch(FName(*FString::Printf(TEXT("%s=%d"), *R.Key, i)), X0 + (i - 1) * Cell, Cy, Cell, Ch, true, bDown);
			const bool bOn = i <= R.Value;
			const float Hh = (bOn ? 14.f : 9.f) * S + 6.f * S * E;
			Box(X0 + (i - 1) * Cell + 1.5f * S, My - Hh * 0.5f, Cell - 3.f * S, Hh, bOn ? Fade(FMath::Lerp(Gold, GoldUp, E), A) : FLinearColor(0.30f, 0.42f, 0.75f, (0.35f + 0.5f * E) * A));
		}
		Text(FString::FromInt(R.Value), X + W, Y + (H - Measure(TEXT("0"), 26.f, true).Y) * 0.5f, 26.f, Fade(GoldUp, A), true, EAlign::Right);
		return;
	}
	const int32 N = R.Options.Num();
	float Cell = 62.f * S;
	for (const FString& O : R.Options) Cell = FMath::Max(Cell, Measure(O, 19.f, true).X + 26.f * S);
	const float X0 = X + W - Cell * N;
	Cut(X0, Cy, Cell * N, Ch, 7.f * S, FLinearColor(0.004f, 0.010f, 0.036f, 0.75f * A));
	Nine(288, 16, 256, 64, X0, Cy, Cell * N, Ch, 11.f * S, Fade(Rim0, A));
	for (int32 i = 0; i < N; i++)
	{
		const float Ox = X0 + i * Cell;
		const float E = Touch(FName(*FString::Printf(TEXT("%s=%d"), *R.Key, i)), Ox, Cy, Cell, Ch, true, bDown);
		const bool bOn = i == R.Value;
		if (bOn) { Cut(Ox + 3.f * S, Cy + 3.f * S, Cell - 6.f * S, Ch - 6.f * S, 5.f * S, Fade(FMath::Lerp(Gold, GoldUp, 0.3f + 0.7f * E), A)); }
		else if (E > 0.f) Cut(Ox + 3.f * S, Cy + 3.f * S, Cell - 6.f * S, Ch - 6.f * S, 5.f * S, FLinearColor(0.10f, 0.19f, 0.44f, 0.8f * E * A));
		Text(R.Options[i], Ox + Cell * 0.5f, Cy + (Ch - Measure(R.Options[i], 19.f, true).Y) * 0.5f, 19.f, Fade(bOn ? Ink : FMath::Lerp(Soft, White, E), A), true, EAlign::Centre);
	}
}

// Settings, controls, pause, briefing and results: one column on the left, the world stays visible on the right
void ALOHUD::DrawCard(ALOGameMode* G)
{
	const FLOCard& C = G->Card;
	const float S = Ui(), Cw = Canvas->ClipX, Ch = Canvas->ClipY;
	const float In = EaseOut(CardAge / 0.28f);
	const float X = 56.f * S - (1.f - In) * 36.f * S;
	const bool bWide = C.bKeys || (C.Rows.Num() > 0 && !C.bRowsLast);
	const float W = FMath::Min((bWide ? 620.f : 430.f) * S, Cw - 2.f * X);

	Picture(TEXT("T_LOFade"), 0.f, 0.f, FMath::Min(Cw, (bWide ? 1120.f : 900.f) * S), Ch, Fade(Navy, 0.95f));
	Tile(16, 704, 256, 256, 0.f, 0.f, 420.f * S, 420.f * S, FLinearColor(0.45f, 0.62f, 1.f, 0.030f));

	const float ButtonH = 48.f * S, Gap = 8.f * S, TitlePx = C.TitleScale > 2.5f ? 84.f : 54.f, StatH = (C.bKeys ? 35.f : 38.f) * S, RowH = 58.f * S;
	const bool bPlate = C.Stats.Num() > 0 || (C.Rows.Num() > 0 && !C.bRowsLast);
	float PlateH = C.Stats.Num() * StatH + (C.bRowsLast ? 0.f : C.Rows.Num() * RowH) + 24.f * S;
	if (!C.TotalValue.IsEmpty()) PlateH += 70.f * S;
	TArray<FString> Lines;
	for (const FString& L : C.Lines) Lines.Append(Wrap(L, 21.f, W));
	float H = TitlePx * 1.16f * S + 16.f * S + Lines.Num() * 28.f * S + C.Buttons.Num() * (ButtonH + Gap);
	if (!C.Kicker.IsEmpty()) H += 26.f * S;
	if (C.bSpinner) H += 40.f * S;
	if (bPlate) H += PlateH + 18.f * S;
	if (C.bRowsLast) H += C.Rows.Num() * RowH + 8.f * S;
	if (!C.Note.IsEmpty()) H += 34.f * S;
	float Y = FMath::Max(14.f * S, (Ch - H) * 0.5f);

	if (!C.Kicker.IsEmpty()) { Caps(C.Kicker, X, Y, 17.f, Fade(Gold, In)); Y += 26.f * S; }
	Text(C.Title, X - 2.f * S, Y - 6.f * S, TitlePx, Fade(White, In), true);
	Y += TitlePx * 1.16f * S + 16.f * S;
	for (const FString& L : Lines) { Text(L, X, Y - 6.f * S, 21.f, Fade(Soft, In)); Y += 28.f * S; }
	if (C.bSpinner)
	{
		// a bar that runs back and forth: the campus build has no percentage to show
		const float T = FMath::Fmod(SpinT * 0.9f, 1.f);
		Box(X, Y + 16.f * S, W, 4.f * S, FLinearColor(0.30f, 0.42f, 0.75f, 0.30f));
		const float A = FMath::Max(0.f, T * 1.3f - 0.3f), B = FMath::Min(1.f, T * 1.3f);
		Box(X + W * A, Y + 16.f * S, W * (B - A), 4.f * S, GoldUp);
		Y += 40.f * S;
	}
	const float Pad = 20.f * S;
	if (bPlate)
	{
		Panel(X, Y, W, PlateH, 14.f * S, In, Fade(Raise, 0.62f), Rim0);
		float Ry = Y + 12.f * S;
		for (int32 i = 0; i < C.Stats.Num(); i++)
		{
			const float A = EaseOut((CardAge - 0.03f * i) / 0.25f);   // rows arrive one after another
			if (i > 0) Box(X + Pad, Ry, W - 2.f * Pad, 1.f, FLinearColor(0.45f, 0.6f, 1.f, 0.10f * A));
			Text(C.Stats[i].Key, X + Pad, Ry + (StatH - Measure(TEXT("A"), 20.f, false).Y) * 0.5f, 20.f, Fade(Soft, A));
			if (C.bKeys)
			{
				TArray<FString> Parts;
				C.Stats[i].Value.ParseIntoArray(Parts, TEXT("|"));
				const float Kh = 25.f * S, Air = 6.f * S;
				float Kw = -Air;
				for (const FString& P : Parts) Kw += Air + (P.StartsWith(TEXT("~")) ? Measure(P.Mid(1), 17.f, false).X : KeyWidth(P, Kh));
				float Kx = X + W - Pad - Kw;
				for (const FString& P : Parts)
				{
					if (P.StartsWith(TEXT("~"))) { Text(P.Mid(1), Kx, Ry + (StatH - Measure(P.Mid(1), 17.f, false).Y) * 0.5f, 17.f, Fade(Quiet, A)); Kx += Measure(P.Mid(1), 17.f, false).X + Air; }
					else Kx += Key(P, Kx, Ry + (StatH - Kh) * 0.5f, Kh, A) + Air;
				}
			}
			else Text(C.Stats[i].Value, X + W - Pad, Ry + (StatH - Measure(TEXT("A"), 24.f, true).Y) * 0.5f, 24.f, Fade(White, A), true, EAlign::Right);
			Ry += StatH;
		}
		if (!C.TotalValue.IsEmpty())
		{
			const float A = EaseOut((CardAge - 0.04f * C.Stats.Num()) / 0.3f);
			Box(X + Pad, Ry + 2.f * S, W - 2.f * Pad, 2.f * S, Fade(Gold, A));
			Caps(C.TotalLabel, X + Pad, Ry + 26.f * S, 20.f, Fade(Gold, A));
			// the score counts up
			const float Count = EaseOut((CardAge - 0.3f) / 0.9f);
			Text(FString::FromInt(FMath::RoundToInt(FCString::Atoi(*C.TotalValue) * Count)), X + W - Pad, Ry + 6.f * S, 54.f, Fade(GoldUp, A), true, EAlign::Right);
			Ry += 70.f * S;
		}
		if (!C.bRowsLast)
			for (int32 i = 0; i < C.Rows.Num(); i++) { Setting(C.Rows[i], X + Pad, Ry, W - 2.f * Pad, RowH, EaseOut((CardAge - 0.03f * i) / 0.25f)); Ry += RowH; }
		Y += PlateH + 18.f * S;
	}
	for (int32 i = 0; i < C.Buttons.Num(); i++)
	{
		// on the wide screens the way back is a small button, not a bar
		Button(C.Buttons[i], X, Y, bWide ? 170.f * S : W, ButtonH, 23.f, EaseOut((CardAge - 0.03f * i) / 0.25f));
		Y += ButtonH + Gap;
	}
	if (C.bRowsLast)
		for (const FLORow& R : C.Rows) { Setting(R, X, Y + 4.f * S, W, RowH, In); Y += RowH + 8.f * S; }
	if (!C.Note.IsEmpty()) Text(C.Note, X, Y + 6.f * S, 17.f, Fade(Soft, 0.85f * In));
}

// The lobby: your student stands in the middle, the menus run down the left, the loadout sits along the bottom,
// and the next mission with its map and the one gold button is bottom right
void ALOHUD::DrawLobby(ALOGameMode* G)
{
	const FLOCard& C = G->Card;
	const float S = Ui(), Cw = Canvas->ClipX, Ch = Canvas->ClipY, In = EaseOut(CardAge / 0.3f), M = 40.f * S;
	Picture(TEXT("T_LOFade"), 0.f, 0.f, 640.f * S, Ch, Fade(Navy, 0.94f));
	Picture(TEXT("T_LOFade"), Cw - 620.f * S, 0.f, 620.f * S, Ch, Fade(Navy, 0.82f), true);
	Tile(288, 960, 64, -256, 0.f, Ch - 260.f * S, Cw, 260.f * S, Fade(Navy, 0.80f));
	Tile(16, 704, 256, 256, 0.f, 0.f, 420.f * S, 420.f * S, FLinearColor(0.45f, 0.62f, 1.f, 0.030f));

	Caps(C.Kicker, M, 34.f * S, 15.f, Fade(Gold, In));
	Text(C.Title.ToUpper(), M - 3.f * S, 46.f * S, 72.f, Fade(White, In), true);

	// level and progress (every point scored counts)
	const int32 Xp = ALOGameMode::Xp(), Level = 1 + Xp / ALOGameMode::XpPerLevel;
	const float Part = float(Xp % ALOGameMode::XpPerLevel) / ALOGameMode::XpPerLevel;
	const float Lw = 286.f * S, Lx = Cw - M - Lw, Ly = 34.f * S;
	Panel(Lx, Ly, Lw, 66.f * S, 12.f * S, In, Fade(Raise, 0.72f), Rim0);
	Cut(Lx + 9.f * S, Ly + 9.f * S, 48.f * S, 48.f * S, 10.f * S, Fade(Gold, In));
	Nine(560, 16, 256, 64, Lx + 9.f * S, Ly + 9.f * S, 48.f * S, 48.f * S, 16.f * S, FLinearColor(1.f, 0.95f, 0.75f, 0.45f * In));
	Text(FString::FromInt(Level), Lx + 33.f * S, Ly + 9.f * S + (48.f * S - Measure(TEXT("0"), 34.f, true).Y) * 0.5f, 34.f, Fade(Ink, In), true, EAlign::Centre);
	Caps(TEXT("Level"), Lx + 70.f * S, Ly + 11.f * S, 15.f, Fade(White, In));
	Text(FString::Printf(TEXT("%d / %d XP"), Xp % ALOGameMode::XpPerLevel, ALOGameMode::XpPerLevel), Lx + Lw - 14.f * S, Ly + 10.f * S, 16.f, Fade(Soft, In), false, EAlign::Right);
	Box(Lx + 70.f * S, Ly + 41.f * S, Lw - 84.f * S, 7.f * S, FLinearColor(0.004f, 0.010f, 0.036f, 0.8f * In));
	Box(Lx + 70.f * S, Ly + 41.f * S, (Lw - 84.f * S) * Part * In, 7.f * S, GoldUp);

	// menus
	float Y = 152.f * S;
	const FLOButton* Play = nullptr;
	int32 i = 0;
	for (const FLOButton& B : C.Buttons)
	{
		if (B.bPrimary) { Play = &B; continue; }
		Button(B, M, Y, 252.f * S, 48.f * S, 23.f, EaseOut((CardAge - 0.035f * i++) / 0.25f));
		Y += 55.f * S;
	}

	// loadout along the bottom: the real weapon models
	const TCHAR* Guns[3] = { TEXT("T_LOGunRifle"), TEXT("T_LOGunShotgun"), TEXT("T_LOGunPistol") };
	const float Bh = 112.f * S, By = Ch - M - Bh;
	float X = M;
	Caps(TEXT("Loadout"), X, By - 26.f * S, 15.f, Fade(Gold, In));
	for (int32 w = 0; w < 4; w++)
	{
		const float W = (w == 3 ? 92.f : w == 2 ? 150.f : 196.f) * S, A = EaseOut((CardAge - 0.08f - 0.05f * w) / 0.3f);
		Panel(X, By, W, Bh, 12.f * S, A, Fade(Raise, 0.66f), Rim0);
		if (w < 3)
		{
			const FLOWeapon& Gun = ALOPlayer::Weapons[w];
			const float Gw = (w == 2 ? 104.f : 172.f) * S;
			Picture(Guns[w], X + (W - Gw) * 0.5f, By + (w == 2 ? 15.f : 2.f) * S, Gw, Gw * 0.5f, FLinearColor(1.5f, 1.5f, 1.5f, A));
			Text(Gun.Name, X + 13.f * S, By + Bh - 31.f * S, 18.f, Fade(White, A), true);
			Text(FString::FromInt(Gun.Mag), X + W - 13.f * S, By + Bh - 31.f * S, 18.f, Fade(Soft, A), false, EAlign::Right);
		}
		else
		{
			Picture(TEXT("T_LOIconGrenade"), X + 25.f * S, By + 18.f * S, 42.f * S, 42.f * S, Fade(FLinearColor(0.80f, 0.85f, 0.96f), A));
			Text(TEXT("x 3"), X + W * 0.5f, By + Bh - 31.f * S, 18.f, Fade(White, A), true, EAlign::Centre);
		}
		X += W + 10.f * S;
	}

	// the next mission
	const int32 Id = FMath::Clamp(FCString::Atoi(*C.Note), 1, ALOGameMode::Missions().Num());
	const FLOMission& Mi = ALOGameMode::Missions()[Id - 1];
	const float Pw = 340.f * S, Px = Cw - M - Pw, PlayH = 74.f * S, Mh = 236.f * S, Py = Ch - M - PlayH - 12.f * S - Mh, Ph = 142.f * S;
	Panel(Px, Py, Pw, Mh, 14.f * S, In, Fade(Raise, 0.80f), Rim0);
	Framed(*FString::Printf(TEXT("T_LOMission%d"), Id), Px + 2.f, Py + 2.f, Pw - 4.f, Ph, 13.f * S, Fade(White, In));
	Caps(FString::Printf(TEXT("Mission %d"), Id), Px + 18.f * S, Py + Ph - 24.f * S, 15.f, Fade(GoldUp, In));
	Text(Mi.Name, Px + 18.f * S, Py + Ph - 2.f * S, 32.f, Fade(White, In), true);
	const TArray<FString> Brief = Wrap(Mi.Brief, 17.f, Pw - 34.f * S);
	for (int32 k = 0; k < FMath::Min(2, Brief.Num()); k++) Text(Brief[k], Px + 18.f * S, Py + Ph + (40.f + 21.f * k) * S, 17.f, Fade(Soft, In));
	if (Play) Button(*Play, Px, Ch - M - PlayH, Pw, PlayH, 40.f, In);
}

// Every mission as a card with its own piece of the campus map
void ALOHUD::DrawMissions(ALOGameMode* G)
{
	const FLOCard& C = G->Card;
	const float S = Ui(), Cw = Canvas->ClipX, Ch = Canvas->ClipY, In = EaseOut(CardAge / 0.25f), M = 40.f * S, Gap = 16.f * S;
	Box(0.f, 0.f, Cw, Ch, Fade(Navy, 0.90f * In));
	Tile(16, 704, 256, 256, 0.f, 0.f, 420.f * S, 420.f * S, FLinearColor(0.45f, 0.62f, 1.f, 0.030f));
	Text(C.Title, M - 2.f * S, 22.f * S, 54.f, Fade(White, In), true);
	if (C.Lines.Num() > 0) Text(C.Lines[0], Cw - M, 48.f * S, 19.f, Fade(Soft, In), false, EAlign::Right);
	const float Top = 98.f * S, W = (Cw - 2.f * M - 3.f * Gap) / 4.f, H = FMath::Min((Ch - Top - 92.f * S - Gap) * 0.5f, W * 0.84f), Ph = H - 78.f * S;
	int32 i = 0;
	for (const FLOButton& B : C.Buttons)
	{
		if (B.Icon) { Button(B, M, Ch - 70.f * S, 170.f * S, 46.f * S, 23.f, In); continue; }
		const FLOMission& Mi = ALOGameMode::Missions()[i];
		const float A = EaseOut((CardAge - 0.035f * i) / 0.28f), X = M + (i % 4) * (W + Gap), Y = Top + (i / 4) * (H + Gap) + (1.f - A) * 14.f * S;
		bool bDown = false;
		const float E = Touch(B.Id, X, Y, W, H, B.bEnabled, bDown), D = bDown ? 1.5f * S : 0.f, K = 14.f * S, Cc = K * 1.6f;
		const float Dim = B.bEnabled ? 1.f : 0.5f;
		Nine(16, 288, 384, 128, X - Cc, Y - Cc, W + 2.f * Cc, H + 2.f * Cc, 2.f * Cc, FLinearColor(1.f, 0.66f, 0.16f, (0.28f * E + (B.bPrimary ? 0.12f : 0.f)) * A));
		Panel(X + D, Y + D, W - 2.f * D, H - 2.f * D, K, A, FMath::Lerp(Fade(Raise, 0.9f * Dim), FLinearColor(0.070f, 0.140f, 0.34f, 0.96f), E), FMath::Lerp(B.bPrimary ? Fade(Gold, 0.85f) : Rim0, Fade(GoldUp, 0.95f), E));
		const float Lift = B.bEnabled ? 1.f + 0.25f * E : 0.30f;
		Framed(*FString::Printf(TEXT("T_LOMission%d"), i + 1), X + D + 2.f, Y + D + 2.f, W - 2.f * D - 4.f, Ph, K - 1.f, FLinearColor(Lift, Lift, Lift, A));
		if (!B.bEnabled) Picture(TEXT("T_LOIcLock"), X + W * 0.5f - 17.f * S, Y + Ph * 0.5f - 17.f * S, 34.f * S, 34.f * S, Fade(Soft, 0.85f * A));
		const float Tx = X + 16.f * S;
		Caps(FString::Printf(TEXT("Mission %d"), Mi.Id), Tx, Y + Ph - 23.f * S, 14.f, Fade(B.bEnabled ? GoldUp : Quiet, A));
		Text(B.Label, Tx, Y + Ph + 7.f * S, 27.f, Fade(B.bEnabled ? White : Quiet, A), true);
		int32 Foes = 0;
		for (const int32 N : Mi.Waves) Foes += N;
		FString Facts = FString::Printf(TEXT("%d hostiles in %d waves"), Foes, Mi.Waves.Num());
		if (Mi.Hold > 0.f) Facts += FString::Printf(TEXT(", hold %d s"), FMath::RoundToInt32(Mi.Hold));
		Text(Facts, Tx, Y + Ph + 42.f * S, 17.f, Fade(B.bEnabled ? Soft : Quiet, A));
		const int32 Best = ALOGameMode::Best(Mi.Id);
		if (Best > 0)
		{
			Text(FString::FromInt(Best), X + W - 16.f * S, Y + Ph + 7.f * S, 27.f, Fade(GoldUp, A), true, EAlign::Right);
			Picture(TEXT("T_LOIcCheck"), X + W - 40.f * S, Y + 12.f * S, 24.f * S, 24.f * S, Fade(GoldUp, A));
		}
		i++;
	}
}

// The four students by face, with the chosen one standing on the right
void ALOHUD::DrawStudents(ALOGameMode* G)
{
	const FLOCard& C = G->Card;
	const float S = Ui(), Cw = Canvas->ClipX, Ch = Canvas->ClipY, In = EaseOut(CardAge / 0.28f), X0 = 40.f * S, W = 520.f * S, Gap = 14.f * S;
	Picture(TEXT("T_LOFade"), 0.f, 0.f, FMath::Min(Cw, 1000.f * S), Ch, Fade(Navy, 0.95f));
	Tile(16, 704, 256, 256, 0.f, 0.f, 420.f * S, 420.f * S, FLinearColor(0.45f, 0.62f, 1.f, 0.030f));
	Text(C.Title, X0 - 2.f * S, 22.f * S, 54.f, Fade(White, In), true);
	const float Top = 98.f * S, Cell = (W - Gap) * 0.5f, H = FMath::Min(Cell * 1.0f, (Ch - Top - 160.f * S - Gap) * 0.5f), Ph = H - 58.f * S;
	int32 i = 0;
	for (const FLOButton& B : C.Buttons)
	{
		if (B.Icon) { Button(B, X0, Ch - 66.f * S, 170.f * S, 46.f * S, 23.f, In); continue; }
		const float A = EaseOut((CardAge - 0.04f * i) / 0.28f), X = X0 + (i % 2) * (Cell + Gap), Y = Top + (i / 2) * (H + Gap), K = 14.f * S, Cc = K * 1.6f;
		bool bDown = false;
		const float E = Touch(B.Id, X, Y, Cell, H, true, bDown);
		Nine(16, 288, 384, 128, X - Cc, Y - Cc, Cell + 2.f * Cc, H + 2.f * Cc, 2.f * Cc, FLinearColor(1.f, 0.66f, 0.16f, (0.22f * E + (B.bPrimary ? 0.22f : 0.f)) * A));
		Panel(X, Y, Cell, H, K, A, FMath::Lerp(Fade(Raise, 0.92f), FLinearColor(0.085f, 0.165f, 0.40f, 0.96f), FMath::Max(E, B.bPrimary ? 0.7f : 0.f)), B.bPrimary ? Fade(GoldUp, 0.95f) : FMath::Lerp(Rim0, Fade(GoldUp, 0.8f), E));
		const float Lift = B.bPrimary ? 1.12f : 0.82f + 0.25f * E;
		Framed(*FString::Printf(TEXT("T_LOFace%d"), i + 1), X + 2.f, Y + 4.f * S, Cell - 4.f, Ph, K, FLinearColor(Lift, Lift, Lift, A));
		Box(X + 2.f, Y + 4.f * S + Ph, Cell - 4.f, 1.f, FLinearColor(0.45f, 0.6f, 1.f, 0.25f * A));
		Text(B.Label, X + 16.f * S, Y + Ph + 7.f * S, 23.f, Fade(White, A), true);
		Text(LOStudents::All()[i].Outfit, X + 16.f * S, Y + Ph + 32.f * S, 16.f, Fade(Soft, A));
		if (B.bPrimary)
		{
			Disc(X + Cell - 24.f * S, Y + 24.f * S, 14.f * S, Fade(GoldUp, A));
			Picture(TEXT("T_LOIcCheck"), X + Cell - 34.f * S, Y + 14.f * S, 20.f * S, 20.f * S, Fade(Ink, A));
		}
		i++;
	}
	for (const FLORow& R : C.Rows) Setting(R, X0, Top + 2.f * H + Gap + 8.f * S, W, 56.f * S, In);
}

// ------------------------------------------------------------------------------------------------ in mission
void ALOHUD::DrawPlay(ALOGameMode* G)
{
	ALOPlayer* P = G->Player;
	const float S = Ui(), Cw = Canvas->ClipX, Ch = Canvas->ClipY, Cx = Cw * 0.5f, Cy = Ch * 0.5f;

	// damage: the edges redden, and pulse when health is low
	const float Frac = P->Health / ALOPlayer::MaxHealth;
	const float Low = FMath::Clamp((0.45f - Frac) / 0.45f, 0.f, 1.f);
	const float Edge = FMath::Clamp(G->HurtLeft, 0.f, 1.f) * 0.55f + Low * (0.45f + 0.18f * FMath::Sin(SpinT * 6.f));
	if (Edge > 0.01f) Picture(TEXT("T_LOVignette"), 0.f, 0.f, Cw, Ch, FLinearColor(0.55f, 0.01f, 0.01f, FMath::Min(0.85f, Edge)));
	if (G->HurtLeft > 0.f)
	{
		// an arc towards whoever is shooting
		const float A = FMath::Clamp(G->HurtLeft * 1.6f, 0.f, 1.f);
		for (int32 i = -7; i < 7; i++)
		{
			auto At = [&](float Deg, float R) { const float T = FMath::DegreesToRadians(G->HurtAngle + Deg); return FVector2D(Cx + FMath::Sin(T) * R, Cy - FMath::Cos(T) * R); };
			const float Thick = (13.f - FMath::Abs(i + 0.5f) * 1.5f) * S;
			Poly({ At(i * 3.2f, 168.f * S), At((i + 1) * 3.2f, 168.f * S), At((i + 1) * 3.2f, 168.f * S - Thick), At(i * 3.2f, 168.f * S - Thick) }, Fade(Red, A));
		}
	}

	if (P->bGrenadeReady) DrawGrenadeArc(G);
	DrawCrosshair(G);
	DrawCompass(G);
	DrawRadar(G);
	DrawWeapon(G);
	DrawHealth(G);
	DrawStreaks(G);
	DrawAwards(G);
	Text(G->Hint, Cx, Ch * 0.72f, 26.f, GoldUp, true, EAlign::Centre);

	// kill feed (top right): slides in, fades out
	float Fy = 40.f * S;
	for (const FLOFeed& F : G->Feed)
	{
		const float A = FMath::Clamp(4.f - F.Age, 0.f, 1.f) * EaseOut(F.Age / 0.18f);
		const float W = Measure(F.Text, 20.f, true).X + 28.f * S;
		const float X = Cw - 16.f * S - W + (1.f - EaseOut(F.Age / 0.18f)) * 60.f * S;
		Panel(X, Fy, W, 30.f * S, 7.f * S, A, Fade(Navy, 0.86f), Fade(F.Color, 0.5f));
		Text(F.Text, X + 12.f * S, Fy + 2.f * S, 20.f, Fade(F.Color, A), true);
		Fy += 35.f * S * FMath::Clamp((4.f - F.Age) * 4.f, 0.f, 1.f);
	}

	// the zone, marked in the world with its distance
	if (G->bZone)
	{
		const FVector Sc = Canvas->Project(G->ZoneCenter + FVector(0, 0, 350.f));
		if (Sc.Z > 0.f)
		{
			const float R = 9.f * S;
			Diamond(Sc.X, Sc.Y, R, GoldUp);
			Text(FString::Printf(TEXT("ZONE  %d m"), FMath::RoundToInt32(FVector::Dist2D(P->FeetPosition(), G->ZoneCenter) / 100.f)), Sc.X, Sc.Y + 12.f * S, 18.f, White, true, EAlign::Centre);
		}
	}
	if (G->bMapOpen) DrawMap(G);
}

// Points beside the crosshair, awards under them
void ALOHUD::DrawAwards(ALOGameMode* G)
{
	const float S = Ui(), Cx = Canvas->ClipX * 0.5f, Cy = Canvas->ClipY * 0.5f;
	if (G->PopLeft > 0.f)
	{
		const float A = FMath::Clamp(G->PopLeft * 3.f, 0.f, 1.f), Pop = FMath::Clamp((G->PopLeft - 1.45f) / 0.15f, 0.f, 1.f);
		Text(FString::Printf(TEXT("+%d"), G->PopScore), Cx + 46.f * S, Cy - 40.f * S - 5.f * S * Pop, 32.f + 8.f * Pop, Fade(GoldUp, A), true);
	}
	float Y = Cy + 104.f * S;
	for (const FLOMedal& M : G->Medals)
	{
		const float In = EaseOut(M.Age / 0.16f), A = In * FMath::Clamp((2.6f - M.Age) * 3.f, 0.f, 1.f);
		const FString T = M.Points > 0 ? FString::Printf(TEXT("%s   +%d"), *M.Text, M.Points) : M.Text;
		const float W = Measure(T, 21.f, true).X + 40.f * S;
		Panel(Cx - W * 0.5f * In, Y, W * In, 31.f * S, 8.f * S, A, Fade(Navy, 0.8f), Fade(GoldUp, 0.8f));
		Text(T, Cx, Y + 2.f * S, 21.f, Fade(M.Points > 0 ? GoldUp : White, A), true, EAlign::Centre);
		Y += 36.f * S * In;
	}
}

// Kill streaks on the right edge: a row of pips fills towards each one, and it lights up when it can be called in
void ALOHUD::DrawStreaks(ALOGameMode* G)
{
	const float S = Ui(), W = 154.f * S, H = 50.f * S, X = Canvas->ClipX - W - 18.f * S;
	float Y = Canvas->ClipY * 0.42f;
	const struct { const TCHAR* Name; const TCHAR* Press; const TCHAR* Icon; int32 Need; bool bReady; } Rows[2] = {
		{ TEXT("Air strike"), TEXT("5"), TEXT("T_LOIcStrike"), ALOGameMode::StrikeKills, G->bStrikeReady }, { TEXT("UAV"), TEXT("4"), TEXT("T_LOIcUav"), ALOGameMode::UavKills, G->bUavReady } };
	for (const auto& R : Rows)
	{
		const float Pulse = 0.85f + 0.15f * FMath::Sin(SpinT * 6.f);
		if (R.bReady) Nine(16, 288, 384, 128, X - 16.f * S, Y - 16.f * S, W + 32.f * S, H + 32.f * S, 32.f * S, FLinearColor(1.f, 0.66f, 0.16f, 0.45f * Pulse));
		Panel(X, Y, W, H, 10.f * S, 1.f, R.bReady ? Fade(GoldUp, 0.95f) : Fade(Navy, 0.84f), R.bReady ? FLinearColor(1.f, 0.92f, 0.62f, 0.8f) : Rim0);
		Picture(R.Icon, X + 11.f * S, Y + 13.f * S, 24.f * S, 24.f * S, R.bReady ? Ink : Soft);
		Text(R.Name, X + 44.f * S, Y + 6.f * S, 18.f, R.bReady ? Ink : Soft, true);
		if (R.bReady) Key(R.Press, X + W - 30.f * S, Y + 6.f * S, 21.f * S, 1.f, true);
		const float Cell = (W - 56.f * S) / R.Need;
		for (int32 i = 0; i < R.Need; i++)
			Box(X + 44.f * S + i * Cell, Y + 34.f * S, Cell - 3.f * S, 5.f * S, R.bReady ? Ink : i < G->Streak ? GoldUp : FLinearColor(0.30f, 0.42f, 0.75f, 0.45f));
		Y += H + 8.f * S;
	}
}

void ALOHUD::DrawCompass(ALOGameMode* G)
{
	ALOPlayer* P = G->Player;
	const float S = Ui(), Cx = Canvas->ClipX * 0.5f, Y = 12.f * S;
	const float W = 460.f * S, H = 34.f * S, PerDeg = W / 120.f;
	Picture(TEXT("T_LOFade"), Cx, Y, W * 0.62f, H, Fade(Navy, 0.75f));
	Picture(TEXT("T_LOFade"), Cx - W * 0.62f, Y, W * 0.62f, H, Fade(Navy, 0.75f), true);
	auto Place = [&](float Deg, float& X, float& A)
	{
		const float D = FMath::FindDeltaAngleDegrees(P->Yaw, Deg);
		X = Cx + D * PerDeg;
		A = FMath::Clamp((60.f - FMath::Abs(D)) / 16.f, 0.f, 1.f);
		return FMath::Abs(D) < 60.f;
	};
	const TCHAR* Names[8] = { TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"), TEXT("S"), TEXT("SW"), TEXT("W"), TEXT("NW") };
	for (int32 d = 0; d < 360; d += 15)
	{
		float X, A;
		if (!Place(float(d), X, A)) continue;
		if (d % 45 == 0) Text(Names[d / 45], X, Y + 2.f * S, d % 90 == 0 ? 23.f : 18.f, Fade(d == 0 ? GoldUp : White, A), true, EAlign::Centre);
		else Box(X - 1.f * S, Y + 12.f * S, 2.f * S, 8.f * S, Fade(Soft, 0.8f * A));
	}
	Box(Cx - 1.f * S, Y + H - 5.f * S, 2.f * S, 7.f * S, White);
	const FVector Me = P->FeetPosition();
	float X, A;
	// hostiles the radar may show
	for (const ALOSoldier* Sd : G->Soldiers)
		if (IsValid(Sd) && G->RadarShows(Sd) && Place(Bearing(Me, Sd->GetActorLocation()), X, A))
			Diamond(X, Y + H - 3.f * S, 5.f * S, Fade(FLinearColor(1.f, 0.14f, 0.09f), A));
	if (G->bZone && Place(Bearing(Me, G->ZoneCenter), X, A))
		Diamond(X, Y + H - 3.f * S, 8.f * S, Fade(GoldUp, A));
	else if (G->Campus)
		if (const FLOLandmark* L = G->Campus->FindLandmark(G->TargetKey))
			if (Place(Bearing(Me, L->Pos), X, A))
				Diamond(X, Y + H - 3.f * S, 6.f * S, Fade(GoldUp, A));

	const float Fw = FMath::Max(Measure(G->Objective, 21.f, true).X, Measure(G->ScoreLine, 17.f, false).X) * 0.5f + 46.f * S;
	Picture(TEXT("T_LOFade"), Cx, Y + H + 7.f * S, Fw, 50.f * S, Fade(Navy, 0.62f));
	Picture(TEXT("T_LOFade"), Cx - Fw, Y + H + 7.f * S, Fw, 50.f * S, Fade(Navy, 0.62f), true);
	Text(G->Objective, Cx, Y + H + 8.f * S, 21.f, White, true, EAlign::Centre);
	Text(G->ScoreLine, Cx, Y + H + 33.f * S, 17.f, FLinearColor(0.78f, 0.84f, 0.95f), false, EAlign::Centre);
}

void ALOHUD::DrawCrosshair(ALOGameMode* G)
{
	ALOPlayer* P = G->Player;
	const float S = Ui(), Cx = Canvas->ClipX * 0.5f, Cy = Canvas->ClipY * 0.5f;
	const FLOWeapon& W = ALOPlayer::Weapons[P->Current];
	const FLinearColor Ch = P->bOnHostile ? FLinearColor(1.f, 0.16f, 0.10f) : White;

	// the gap follows the real spread; in first person the iron sights take over when aiming
	const float A = P->bThird ? 1.f : 1.f - FMath::Clamp(P->Aim * 1.6f, 0.f, 1.f);
	if (A > 0.02f)
	{
		const float Gap = FMath::Max(4.f * S, P->SpreadPixels(Canvas->ClipX)), Len = 10.f * S, T = 2.f * S;
		const FLinearColor Shade(0, 0, 0, 0.45f * A), Col = Fade(Ch, 0.95f * A);
		auto Bar = [&](float X, float Y, float Bw, float Bh) { Box(X - 1.f, Y - 1.f, Bw + 2.f, Bh + 2.f, Shade); Box(X, Y, Bw, Bh, Col); };
		Bar(Cx - Gap - Len, Cy - T * 0.5f, Len, T);
		Bar(Cx + Gap, Cy - T * 0.5f, Len, T);
		Bar(Cx - T * 0.5f, Cy + Gap, T, Len);
		if (W.Pellets > 1) Bar(Cx - T * 0.5f, Cy - Gap - Len, T, Len);
		Bar(Cx - T * 0.5f, Cy - T * 0.5f, T, T);
	}
	// the red dot of the rifle's sight
	if (P->HasRedDot() && P->Aim > 0.75f)
	{
		const float K = FMath::Clamp((P->Aim - 0.75f) * 4.f, 0.f, 1.f), D = FMath::Max(2.f, FMath::RoundToFloat(2.5f * S));
		Box(Cx - D * 1.6f, Cy - D * 1.6f, D * 3.2f, D * 3.2f, FLinearColor(1.f, 0.10f, 0.05f, 0.22f * K));
		Box(Cx - D, Cy - D * 0.6f, D * 2.f, D * 1.2f, FLinearColor(1.f, 0.16f, 0.08f, K));
		Box(Cx - D * 0.6f, Cy - D, D * 1.2f, D * 2.f, FLinearColor(1.f, 0.16f, 0.08f, K));
	}
	// a cross where the bullet will really land, when a wall or a corner is in the way
	if (P->bBlocked)
	{
		const FVector B = Canvas->Project(P->BlockPoint);
		if (B.Z > 0.f)
		{
			const float R = 6.f * S;
			Stroke({ B.X - R, B.Y - R }, { B.X + R, B.Y + R }, Red, 2.4f * S);
			Stroke({ B.X - R, B.Y + R }, { B.X + R, B.Y - R }, Red, 2.4f * S);
		}
	}
	// the enemy being aimed at: health and distance over his head
	if (const ALOSoldier* T = P->Focus.Get(); T && T->IsAlive() && P->FocusLeft > 0.f)
	{
		const FVector B = Canvas->Project(T->GetActorLocation() + FVector(0, 0, 205.f));
		if (B.Z > 0.f)
		{
			const float K = FMath::Clamp(P->FocusLeft / 0.4f, 0.f, 1.f), Bw = 58.f * S, Bh = 5.f * S;
			Box(B.X - Bw * 0.5f - 1.f, B.Y - Bh - 1.f, Bw + 2.f, Bh + 2.f, FLinearColor(0, 0, 0, 0.6f * K));
			Box(B.X - Bw * 0.5f, B.Y - Bh, Bw * T->HealthFraction(), Bh, FLinearColor(1.f, 0.16f, 0.10f, 0.95f * K));
			Text(FString::Printf(TEXT("%d m"), FMath::RoundToInt32(FVector::Dist(T->GetActorLocation(), P->GetActorLocation()) / 100.f)), B.X, B.Y - Bh - 21.f * S, 16.f, Fade(White, 0.9f * K), true, EAlign::Centre);
		}
	}
	// hit marker: snaps out and settles; red and bigger for a kill
	if (G->HitMarker > 0.f)
	{
		const float K = FMath::Clamp(G->HitMarker / 0.2f, 0.f, 1.f), In = (6.f + 5.f * K) * S, Out = In + (G->bHitKill ? 13.f : 9.f) * S;
		const FLinearColor Hm = G->bHitKill ? FLinearColor(1.f, 0.12f, 0.08f) : White;
		for (const FVector2D& D : { FVector2D(1, 1), FVector2D(-1, 1), FVector2D(1, -1), FVector2D(-1, -1) })
			Stroke({ Cx + D.X * In, Cy + D.Y * In }, { Cx + D.X * Out, Cy + D.Y * Out }, Hm, 2.6f * S);
	}

	// what to do next, right where the eyes are
	const int32 Mag = P->InMag[P->Current], Res = P->Reserve[P->Current];
	const float Y = Cy + 64.f * S;
	if (P->IsReloading())
	{
		const float T = P->ReloadFraction(), Bw = 120.f * S;
		Box(Cx - Bw * 0.5f, Y + 8.f * S, Bw, 4.f * S, FLinearColor(0, 0, 0, 0.5f));
		Box(Cx - Bw * 0.5f, Y + 8.f * S, Bw * T, 4.f * S, GoldUp);
		Text(TEXT("RELOADING"), Cx, Y + 14.f * S, 17.f, White, true, EAlign::Centre);
	}
	else if (Mag == 0 && Res == 0) Text(TEXT("NO AMMO  -  SWITCH WEAPON 1 / 2 / 3"), Cx, Y, 21.f, FLinearColor(1.f, 0.2f, 0.14f), true, EAlign::Centre);
	else if (Mag <= W.Mag / 5 && Res > 0)
	{
		const float Kh = 26.f * S, Wide = Measure(TEXT("RELOAD"), 21.f, true).X + KeyWidth(TEXT("R"), Kh) + 9.f * S, Beat = 0.75f + 0.25f * FMath::Sin(SpinT * 8.f);
		const float Kw = Key(TEXT("R"), Cx - Wide * 0.5f, Y, Kh, Beat);
		Text(TEXT("RELOAD"), Cx - Wide * 0.5f + Kw + 9.f * S, Y + (Kh - Measure(TEXT("R"), 21.f, true).Y) * 0.5f, 21.f, Fade(GoldUp, Beat), true);
	}
}

void ALOHUD::DrawWeapon(ALOGameMode* G)
{
	ALOPlayer* P = G->Player;
	const float S = Ui(), Cw = Canvas->ClipX, Ch = Canvas->ClipY;
	const FLOWeapon& W = ALOPlayer::Weapons[P->Current];
	const TCHAR* Icons[3] = { TEXT("T_LOIconRifle"), TEXT("T_LOIconShotgun"), TEXT("T_LOIconPistol") };
	const float Pw = 312.f * S, Ph = 108.f * S, X = Cw - Pw - 18.f * S, Y = Ch - Ph - 18.f * S;
	const int32 Mag = P->InMag[P->Current];

	if (WeaponWas != P->Current) { WeaponWas = P->Current; AmmoWas = Mag; WeaponShow = 2.5f; }
	if (Mag != AmmoWas) { AmmoPunch = Mag < AmmoWas ? 1.f : 0.f; AmmoWas = Mag; }
	AmmoPunch = FMath::Max(0.f, AmmoPunch - RealDt * 8.f);
	WeaponShow = FMath::Max(0.f, WeaponShow - RealDt);

	Panel(X, Y, Pw, Ph, 14.f * S, 1.f);
	const TCHAR* Guns[3] = { TEXT("T_LOGunRifle"), TEXT("T_LOGunShotgun"), TEXT("T_LOGunPistol") };
	const float Iw = (P->Current == 2 ? 104.f : 156.f) * S;
	if (Find(Guns[P->Current])) Picture(Guns[P->Current], X + 13.f * S + (156.f * S - Iw) * 0.25f, Y + (P->Current == 2 ? 14.f : 0.f) * S, Iw, Iw * 0.5f, FLinearColor(1.7f, 1.7f, 1.7f, 1.f));
	else Picture(Icons[P->Current], X + 16.f * S, Y + 12.f * S, Iw, 50.f * S, White);
	Text(W.Name, X + 16.f * S, Y + Ph - 32.f * S, 18.f, Soft, true);

	const bool bLow = Mag <= W.Mag / 5;
	const FString M = FString::FromInt(Mag), R = FString::FromInt(P->Reserve[P->Current]);
	const float Rw = Measure(R, 24.f, false).X;
	Text(R, X + Pw - 16.f * S, Y + 34.f * S, 24.f, Soft, false, EAlign::Right);
	Text(M, X + Pw - 26.f * S - Rw, Y + 4.f * S - 3.f * S * AmmoPunch, 54.f, bLow ? FLinearColor(1.f, 0.2f, 0.12f) : White, true, EAlign::Right);
	// the magazine as a row of rounds
	const float Bx = X + 182.f * S, Bw = Pw - 198.f * S;
	const int32 N = FMath::Min(30, W.Mag);
	const float Cell = Bw / N;
	for (int32 i = 0; i < N; i++)
		Box(Bx + i * Cell, Y + 78.f * S, FMath::Max(1.f, Cell - 1.5f * S), 9.f * S, i < Mag ? (bLow ? Red : GoldUp) : Fade(Quiet, 0.45f));

	// grenades, above the panel
	for (int32 i = 0; i < 3; i++)
		Picture(TEXT("T_LOIconGrenade"), X + Pw - (28.f + i * 26.f) * S, Y - 32.f * S, 24.f * S, 24.f * S, i < P->Grenades ? White : Fade(Quiet, 0.4f));
	// the other weapons, for a moment after switching
	const float Sa = FMath::Clamp(WeaponShow * 2.f, 0.f, 1.f);
	if (Sa > 0.f)
		for (int32 i = 0; i < 3; i++)
		{
			const float Sy = Y - (42.f + (3 - i) * 40.f) * S, Sx = X + Pw - 150.f * S;
			const bool bOn = i == P->Current;
			Panel(Sx, Sy, 150.f * S, 35.f * S, 8.f * S, Sa, Fade(bOn ? GoldUp : Navy, bOn ? 0.95f : 0.6f), Rim0);
			Text(FString::FromInt(i + 1), Sx + 12.f * S, Sy + 5.f * S, 19.f, Fade(bOn ? Ink : Soft, Sa), true);
			Picture(Icons[i], Sx + 36.f * S, Sy + 3.f * S, (i == 2 ? 42.f : 88.f) * S, 29.f * S, Fade(bOn ? Ink : White, Sa));
		}
}

void ALOHUD::DrawHealth(ALOGameMode* G)
{
	ALOPlayer* P = G->Player;
	const float S = Ui(), Ch = Canvas->ClipY;
	// full and out of danger: fade back; hurt: back at once, with the lost part draining away
	const bool bCalm = P->Health >= ALOPlayer::MaxHealth - 0.5f && GetWorld()->GetTimeSeconds() - P->LastHurt > 5.f;
	HealthShow = FMath::FInterpConstantTo(HealthShow, bCalm ? 0.35f : 1.f, RealDt, bCalm ? 1.2f : 8.f);
	HealthLag = P->Health > HealthLag ? P->Health : FMath::FInterpConstantTo(HealthLag, P->Health, RealDt, 45.f);
	const float A = HealthShow, Frac = P->Health / ALOPlayer::MaxHealth, Lag = HealthLag / ALOPlayer::MaxHealth;
	const float W = 292.f * S, H = 50.f * S, X = 18.f * S, Y = Ch - H - 18.f * S;
	const bool bLow = Frac < 0.35f;
	Panel(X, Y, W, H, 12.f * S, A);
	const FLinearColor Hc = bLow ? FLinearColor(1.f, 0.2f, 0.12f) : White;
	Picture(TEXT("T_LOIcHealth"), X + 14.f * S, Y + 15.f * S, 20.f * S, 20.f * S, Fade(bLow ? Hc : GoldUp, A));
	Text(FString::FromInt(FMath::CeilToInt(P->Health)), X + 44.f * S, Y + (H - Measure(TEXT("0"), 32.f, true).Y) * 0.5f, 32.f, Fade(Hc, A), true);
	const float Bx = X + 98.f * S, Bw = W - 112.f * S, By = Y + 20.f * S, Bh = 10.f * S;
	constexpr int32 Cells = 5;
	const float Cell = Bw / Cells;
	for (int32 i = 0; i < Cells; i++)
	{
		const float C0 = float(i) / Cells, Cwid = Cell - 3.f * S;
		const float Now = FMath::Clamp((Frac - C0) * Cells, 0.f, 1.f), Was = FMath::Clamp((Lag - C0) * Cells, 0.f, 1.f);
		Box(Bx + i * Cell, By, Cwid, Bh, Fade(FLinearColor(0, 0, 0, 0.55f), A));
		if (Was > Now) Box(Bx + i * Cell + Cwid * Now, By, Cwid * (Was - Now), Bh, Fade(FLinearColor(1.f, 0.35f, 0.2f), A));
		if (Now > 0.f) Box(Bx + i * Cell, By, Cwid * Now, Bh, Fade(bLow ? Red : White, A));
	}
}

void ALOHUD::DrawGrenadeArc(ALOGameMode* G)
{
	TArray<FVector> Arc;
	G->Player->GrenadeArc(Arc);
	const float S = Ui();
	for (int32 i = 1; i < Arc.Num(); i++)
	{
		const FVector P = Canvas->Project(Arc[i]);
		if (P.Z <= 0.f) continue;
		const float R = FMath::Lerp(4.f, 2.f, float(i) / Arc.Num()) * S;
		if (i + 1 < Arc.Num()) Disc(P.X, P.Y, R * 0.6f, Fade(GoldUp, 0.9f));
		else
		{
			const float Q = 10.f * S;
			Ring(P.X, P.Y, Q, GoldUp);
			Disc(P.X, P.Y, 3.f * S, GoldUp);
		}
	}
}

// ------------------------------------------------------------------------------------------------ radar and map
void ALOHUD::DrawRadar(ALOGameMode* G)
{
	ALOPlayer* P = G->Player;
	ALOCampus* C = G->Campus;
	if (!P || !C) return;
	const float S = Ui();
	const float Size = 176.f * S, X0 = 18.f * S, Y0 = 18.f * S;
	const float Range = 90.f;   // metres from the centre to the edge
	const float K = Size * 0.5f / Range;
	const FVector2D Mid(X0 + Size * 0.5f, Y0 + Size * 0.5f);
	const bool bUav = G->UavLeft > 0.f;
	Panel(X0, Y0, Size, Size, 14.f * S, 1.f, Fade(Navy, 0.74f), bUav ? FLinearColor(0.35f, 0.8f, 1.f, 0.9f) : Rim0);
	UTexture2D* Ground = Find(TEXT("T_LOCampus"));
	const bool bGround = Ground && Ground->GetResource();
	if (bGround)
	{
		// the campus map under the player, turned so that ahead is up
		const float E = Size * 0.5f - 2.f, Q = E - 13.f * S;
		const TArray<FVector2D> P0 = { { -Q, -E }, { E, -E }, { E, Q }, { Q, E }, { -E, E }, { -E, -Q } };
		TArray<FVector2D> Pts, Uv;
		const float Ya = FMath::DegreesToRadians(P->Yaw);
		const FVector2D Fw(FMath::Sin(Ya), FMath::Cos(Ya)), Rt(FMath::Cos(Ya), -FMath::Sin(Ya));
		const FVector Pw = P->FeetPosition();
		for (const FVector2D& V : P0)
		{
			const FVector2D At = FVector2D(Pw.Y, Pw.X) / 100.0 + (Rt * V.X - Fw * V.Y) / K;
			Pts.Add(Mid + V);
			Uv.Add(MapUv(At.X, At.Y));
		}
		Fan(Ground, Pts, Uv, FLinearColor(1.15f, 1.15f, 1.15f, 0.96f));
		Nine(288, 16, 256, 64, X0, Y0, Size, Size, 22.4f * S, bUav ? FLinearColor(0.35f, 0.8f, 1.f, 0.9f) : Fade(Rim0, 0.45f));
	}
	for (int32 i = 1; i <= 2; i++) Ring(Mid.X, Mid.Y, Size * 0.235f * i, FLinearColor(0.45f, 0.62f, 1.f, 0.05f));

	const FVector Pp = P->FeetPosition();
	const float Px = Pp.Y / 100.f, Pz = Pp.X / 100.f;
	const float Yr = FMath::DegreesToRadians(P->Yaw);
	const FVector2D Fwd(FMath::Sin(Yr), FMath::Cos(Yr)), Right(FMath::Cos(Yr), -FMath::Sin(Yr));
	auto ToScreen = [&](float X, float Z, FVector2D& Out)
	{
		const FVector2D D(X - Px, Z - Pz);
		Out = Mid + FVector2D(FVector2D::DotProduct(D, Right), -FVector2D::DotProduct(D, Fwd)) * K;
		return FMath::Abs(Out.X - Mid.X) <= Size * 0.5f && FMath::Abs(Out.Y - Mid.Y) <= Size * 0.5f;
	};

	// nearby buildings from the real map
	for (int32 i = 0; !bGround && i < C->Rings.Num(); i++)
	{
		if (FVector2D::Distance(C->RingCenters[i], FVector2D(Px, Pz)) > Range * 1.5f + C->RingRadii[i]) continue;
		const TArray<FVector2D>& R = C->Rings[i];
		for (int32 j = 0; j < R.Num(); j++)
		{
			FVector2D A, B;
			const bool bA = ToScreen(R[j].X, R[j].Y, A), bB = ToScreen(R[(j + 1) % R.Num()].X, R[(j + 1) % R.Num()].Y, B);
			// walls are cut off at the edge of the radar
			FVector2D From = A, To = B;
			bool bSee = bA || bB || FMath::Min(FVector2D::Distance(A, Mid), FVector2D::Distance(B, Mid)) < Size;
			for (int32 Side = 0; bSee && Side < 4; Side++)
			{
				const FVector2D N = Side == 0 ? FVector2D(1, 0) : Side == 1 ? FVector2D(-1, 0) : Side == 2 ? FVector2D(0, 1) : FVector2D(0, -1);
				const float In = Size * 0.5f - 3.f * S, Da = In - FVector2D::DotProduct(From - Mid, N), Db = In - FVector2D::DotProduct(To - Mid, N);
				if (Da < 0.f && Db < 0.f) bSee = false;
				else if (Da < 0.f) From = FMath::Lerp(From, To, Da / (Da - Db));
				else if (Db < 0.f) To = FMath::Lerp(To, From, Db / (Db - Da));
			}
			if (bSee) Stroke(From, To, FLinearColor(0.50f, 0.62f, 0.88f, 0.75f), 1.4f * S);
		}
	}
	auto Dot = [&](const FVector2D& At, float R, const FLinearColor& Col) { Diamond(At.X, At.Y, R * 1.7f, Fade(Col, 0.25f)); Diamond(At.X, At.Y, R, Col); };
	FVector2D D;
	if (G->bZone && ToScreen(G->ZoneCenter.Y / 100.f, G->ZoneCenter.X / 100.f, D)) Dot(D, 9.f * S, GoldUp);
	for (ALOSoldier* Sd : G->Soldiers)
	{
		if (!IsValid(Sd) || !Sd->IsAlive() || !G->RadarShows(Sd)) continue;
		const FVector L = Sd->GetActorLocation();
		if (ToScreen(L.Y / 100.f, L.X / 100.f, D)) Dot(D, 5.5f * S, FLinearColor(1.f, 0.14f, 0.09f));
	}
	// landmark marker: on the edge when it is off the radar
	const FLOLandmark* Lm = C->FindLandmark(G->TargetKey);
	if (Lm)
	{
		if (!ToScreen(Lm->Pos.Y / 100.f, Lm->Pos.X / 100.f, D)) D = Mid + (D - Mid).GetSafeNormal() * Size * 0.45f;
		Dot(D, 5.f * S, GoldUp);
	}
	// the player: an arrow pointing up
	Tile(416, 432, 128, 128, Mid.X - 9.f * S, Mid.Y - 9.f * S, 18.f * S, 18.f * S, White);
	float Ty = Y0 + Size + 6.f * S;
	if (bUav || Lm) Panel(X0, Ty, Size, (bUav && Lm ? 52.f : 28.f) * S, 7.f * S, 1.f, Fade(Navy, 0.84f), Rim0);
	Ty += 3.f * S;
	if (bUav) { Text(FString::Printf(TEXT("UAV  %ds"), FMath::CeilToInt(G->UavLeft)), X0 + 10.f * S, Ty, 18.f, FLinearColor(0.45f, 0.86f, 1.f), true); Ty += 23.f * S; }
	if (Lm)
	{
		Text(Lm->Label, X0 + 10.f * S, Ty + 1.f * S, 17.f, White);
		Text(FString::Printf(TEXT("%d m"), FMath::RoundToInt32(FVector::Dist2D(Pp, Lm->Pos) / 100.f)), X0 + Size - 10.f * S, Ty + 1.f * S, 17.f, GoldUp, true, EAlign::Right);
	}
}

void ALOHUD::DrawMap(ALOGameMode* G)
{
	ALOCampus* C = G->Campus;
	ALOPlayer* P = G->Player;
	if (!C || !P) return;
	const float S = Ui();
	const float Side = FMath::Min(Canvas->ClipX, Canvas->ClipY) * 0.95f;
	const float X0 = (Canvas->ClipX - Side) * 0.5f, Y0 = (Canvas->ClipY - Side) * 0.5f;
	Box(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0, 0, 0, 0.55f));
	Panel(X0, Y0, Side, Side, 18.f * S, 1.f, Fade(Navy, 0.96f), Rim0);
	Framed(TEXT("T_LOCampus"), X0 + 1.f, Y0 + 1.f, Side - 2.f, Side - 2.f, 18.f * S, FLinearColor(1.1f, 1.1f, 1.1f, 1.f));
	Nine(288, 16, 256, 64, X0, Y0, Side, Side, 28.8f * S, FLinearColor(0.42f, 0.56f, 0.95f, 0.55f));
	auto M = [&](double X, double Z) { return FVector2D(X0, Y0) + MapUv(X, Z) * Side; };

	// names go beside their mark, on whichever side is free, so they never cover each other
	TArray<const FLOLandmark*> Marks;
	for (const FLOLandmark& L : C->Landmarks) if (L.Key == G->TargetKey) Marks.Add(&L);
	for (const FLOLandmark& L : C->Landmarks) if (L.Key != G->TargetKey) Marks.Add(&L);
	TArray<FBox2D> Taken;
	for (const FLOLandmark* L : Marks) { const FVector2D Pt = M(L->Pos.Y / 100.f, L->Pos.X / 100.f), R(6.f * S, 6.f * S); Taken.Add(FBox2D(Pt - R, Pt + R)); }
	for (const FLOLandmark* L : Marks)
	{
		const FVector2D Pt = M(L->Pos.Y / 100.f, L->Pos.X / 100.f);
		const bool bTarget = L->Key == G->TargetKey;
		const FString Name = L->Label + (L->bApprox ? TEXT(" (approx.)") : TEXT(""));
		const float Px = bTarget ? 19.f : 16.f;
		const FVector2D Sz = Measure(Name, Px, bTarget);
		const float Off = 9.f * S;
		FVector2D Best = Pt + FVector2D(Off, -Sz.Y * 0.5f);
		for (int32 Try = 0; Try < 24; Try++)
		{
			const float Ring0 = 1 + Try / 6, Dy = Sz.Y * 0.95f * Ring0;
			const FVector2D At[6] = { { Off, -Sz.Y * 0.5f }, { -Off - Sz.X, -Sz.Y * 0.5f }, { Off, -Sz.Y * 0.5f + Dy }, { Off, -Sz.Y * 0.5f - Dy }, { -Off - Sz.X, -Sz.Y * 0.5f + Dy }, { -Off - Sz.X, -Sz.Y * 0.5f - Dy } };
			const FVector2D T = Pt + At[Try % 6];
			const FBox2D Area(T + FVector2D(0, 3.f * S), T + Sz - FVector2D(0, 3.f * S));
			if (T.X < X0 + 6.f * S || T.X + Sz.X > X0 + Side - 6.f * S || T.Y < Y0 + 4.f * S || T.Y + Sz.Y > Y0 + Side - 30.f * S) continue;
			if (Taken.ContainsByPredicate([&](const FBox2D& O) { return O.Intersect(Area); })) continue;
			Best = T;
			if (Try % 6 > 1) Stroke(Pt, { T.X < Pt.X ? T.X + Sz.X + 2.f * S : T.X - 2.f * S, T.Y + Sz.Y * 0.5f }, Fade(White, 0.5f), 1.f * S);
			break;
		}
		Taken.Add(FBox2D(Best, Best + Sz));
		Cut(Best.X - 4.f * S, Best.Y + 1.f * S, Sz.X + 8.f * S, Sz.Y - 2.f * S, 3.f * S, FLinearColor(0.004f, 0.010f, 0.036f, 0.62f));
		Diamond(Pt.X, Pt.Y, (bTarget ? 8.f : 5.f) * S, bTarget ? GoldUp : White);
		Text(Name, Best.X, Best.Y, Px, bTarget ? GoldUp : White, bTarget);
	}
	for (ALOSoldier* Sd : G->Soldiers)
	{
		if (!IsValid(Sd) || !G->RadarShows(Sd)) continue;
		const FVector L = Sd->GetActorLocation();
		const FVector2D D = M(L.Y / 100.f, L.X / 100.f);
		Diamond(D.X, D.Y, 5.f * S, FLinearColor(1.f, 0.14f, 0.09f));
	}
	const FVector Pp = P->FeetPosition();
	const FVector2D Me = M(Pp.Y / 100.f, Pp.X / 100.f);
	const float Yr = FMath::DegreesToRadians(P->Yaw);
	const FVector2D F(FMath::Sin(Yr), -FMath::Cos(Yr)), Rt(-F.Y, F.X);
	Quad(Me, Rt * 12.f * S, F * -12.f * S, 416, 432, 128, 128, White);
	Text(TEXT("Map data (c) OpenStreetMap contributors"), X0 + 14.f * S, Y0 + Side - 26.f * S, 15.f, Soft);
	const float Mw = Measure(TEXT("Close"), 17.f, true).X + 12.f * S;
	Text(TEXT("Close"), X0 + Side - 30.f * S, Y0 + Side - 30.f * S, 17.f, White, true, EAlign::Right);
	Key(TEXT("M"), X0 + Side - 30.f * S - Mw - 18.f * S, Y0 + Side - 31.f * S, 23.f * S, 1.f);
}
