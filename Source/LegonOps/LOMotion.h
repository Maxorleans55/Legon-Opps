// Legon Ops - motion: Unreal's own damped spring (FMath::SpringDamper) in a small wrapper. The camera, the student's
// body, the first-person gun and the enemies' flinches all move on these, so one event (a shot, a landing, a hit)
// pushes several springs at the same moment and they settle together.
#pragma once

#include "CoreMinimal.h"

struct FLOSpring
{
	float X = 0.f, V = 0.f;

	/** Hz: how quick. Damping: below 1 swings past the target once or twice, 1 does not */
	void Step(float Target, float Dt, float Hz, float Damping) { FMath::SpringDamper(X, V, Target, 0.f, FMath::Min(Dt, 0.1f), Hz, Damping); }
	/** A knock that carries the spring about Peak away before it comes back */
	void Knock(float Peak, float Hz) { V += Peak * Hz * 11.f; }
	void Reset() { X = V = 0.f; }
};
