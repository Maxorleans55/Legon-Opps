// Legon Ops - sound effects synthesised in code (no audio files needed): gunshots are noise bursts through a
// falling low-pass filter with a low thump; UI and feedback sounds are short tone sequences.
#pragma once

#include "CoreMinimal.h"

namespace LOSound
{
	void Init();
	/** Plays a sound with no position (the player's own gun, UI) */
	void Play(const UObject* WorldContext, FName Name, float Pitch = 1.f, float Volume = 1.f);
	/** Plays a sound from a point in the world (enemy fire, explosions, impacts) */
	void PlayAt(const UObject* WorldContext, FName Name, const FVector& Where, float Volume = 1.f);
}
