// Legon Ops - everything drawn on screen, on the canvas: menus and result cards, compass, crosshair, hit markers,
// weapon panel, health, damage direction, grenade arc, kill feed, radar and the campus map.
//
// The rules it follows (from the UI videos listed in the README):
// - three levels: the target and warnings first, ammo and health second, everything else small and quiet
// - things show when they matter: health fades out while it is full, the reload prompt appears when it is needed
// - one look everywhere: navy panels with a cut corner, gold for what you can act on, red only for danger
// - every change moves a little: panels slide in, buttons lean out under the mouse, lost health drains away
#pragma once

#include "CoreMinimal.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/SlateFontInfo.h"
#include "GameFramework/HUD.h"
#include "LOHUD.generated.h"

class ALOGameMode;
struct FLOButton;
struct FLORow;
class UFont;
class UTexture2D;

UCLASS()
class LEGONOPS_API ALOHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	enum class EAlign : uint8 { Left, Centre, Right };

	float FpsSmooth = 60.f, SpinT = 0.f, RealDt = 0.016f;
	double LastReal = 0.0;
	int32 CardSerial = -1;
	float CardAge = 0.f;
	bool bMouseWas = false;
	float HealthLag = 100.f, HealthShow = 1.f, AmmoPunch = 0.f, WeaponShow = 0.f;
	int32 AmmoWas = 0, WeaponWas = -1;
	FName HoverWas, HoverNow, HoverLast;
	float HoverAge = 9.f, SinceClick = 9.f;
	TMap<FName, float> Hover;   // 0..1 per button
	/** Menu buttons drawn this frame (screen rectangle and id), checked against mouse clicks */
	TArray<TPair<FBox2D, FName>> Clickable;
	TSharedPtr<const FCompositeFont> Fonts[2];
	/** Canvas text is skipped unless it carries a font object marked as "runtime"; the real font comes from Fonts */
	UPROPERTY() TObjectPtr<UFont> Carrier;
	UPROPERTY() TMap<FName, TObjectPtr<UTexture2D>> Pictures;

	void DrawCard(ALOGameMode* G);
	void DrawLobby(ALOGameMode* G);
	void DrawMissions(ALOGameMode* G);
	void DrawStudents(ALOGameMode* G);
	/** One menu button; handles hover and clicks */
	void Button(const FLOButton& B, float X, float Y, float W, float H, float Px, float Alpha);
	void Setting(const FLORow& R, float X, float Y, float W, float H, float Alpha);
	/** Makes a rectangle clickable. Returns how far the mouse is over it (0..1); bDown while it is pressed */
	float Touch(FName Id, float X, float Y, float W, float H, bool bEnabled, bool& bDown);
	void DrawPlay(ALOGameMode* G);
	void DrawAwards(ALOGameMode* G);
	void DrawStreaks(ALOGameMode* G);
	void DrawCompass(ALOGameMode* G);
	void DrawCrosshair(ALOGameMode* G);
	void DrawWeapon(ALOGameMode* G);
	void DrawHealth(ALOGameMode* G);
	void DrawGrenadeArc(ALOGameMode* G);
	void DrawRadar(ALOGameMode* G);
	void DrawMap(ALOGameMode* G);

	/** Px is the text height at 760 lines; it grows with the screen */
	void Text(const FString& S, float X, float Y, float Px, const FLinearColor& Color, bool bBold = false, EAlign Align = EAlign::Left);
	FVector2D Measure(const FString& S, float Px, bool bBold);
	FSlateFontInfo Font(float Px, bool bBold);
	void Box(float X, float Y, float W, float H, const FLinearColor& Color);
	/** A shape with its top-left and bottom-right corners cut */
	void Cut(float X, float Y, float W, float H, float Corner, const FLinearColor& Color);
	/** The standard surface: shadow, fill, light from above and a thin edge */
	void Panel(float X, float Y, float W, float H, float Corner, float Alpha, const FLinearColor& Fill, const FLinearColor& Rim);
	void Panel(float X, float Y, float W, float H, float Corner, float Alpha);
	/** Small capitals with air between them */
	void Caps(const FString& S, float X, float Y, float Px, const FLinearColor& Color, EAlign Align = EAlign::Left);
	/** A key cap with its letter; returns its width */
	float Key(const FString& S, float X, float Y, float H, float Alpha, bool bDark = false);
	float KeyWidth(const FString& S, float H);
	TArray<FString> Wrap(const FString& S, float Px, float Width, bool bBold = false);

	// drawing from the sheet T_LOKit (Tools/Art/make_ui_kit.py): U, V, Tw, Th are pixels on it
	UTexture2D* Sheet();
	bool Tile(float U, float V, float Tw, float Th, float X, float Y, float W, float H, const FLinearColor& Color);
	bool Nine(float U, float V, float Side, float Tc, float X, float Y, float W, float H, float Corner, const FLinearColor& Color);
	void Quad(const FVector2D& Mid, const FVector2D& Ax, const FVector2D& Ay, float U, float V, float Tw, float Th, const FLinearColor& Color);
	/** A line with smooth sides */
	void Stroke(const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thick);
	void Diamond(float X, float Y, float R, const FLinearColor& Color);
	void Disc(float X, float Y, float R, const FLinearColor& Color);
	void Ring(float X, float Y, float R, const FLinearColor& Color);
	void Poly(const TArray<FVector2D>& Points, const FLinearColor& Color);
	void Picture(const TCHAR* Name, float X, float Y, float W, float H, const FLinearColor& Tint, bool bFlip = false);
	/** A picture fitted into a cut-corner shape; what sticks out is cropped */
	void Framed(const TCHAR* Name, float X, float Y, float W, float H, float Corner, const FLinearColor& Tint);
	UTexture2D* Find(const TCHAR* Name);
	/** A flat shape filled with part of a picture */
	void Fan(UTexture2D* T, const TArray<FVector2D>& P, const TArray<FVector2D>& Uv, const FLinearColor& Tint);
	float Spacing = 0.f;
	float Ui() const;
};
