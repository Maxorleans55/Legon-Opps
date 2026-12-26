// Legon Ops - loads the CC0 Ultimate Gun Pack models by Quaternius (OBJ + MTL text in Content/LegonOps/Guns)
// into a procedural mesh at runtime, one mesh section per material colour.
#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;
class USceneComponent;

namespace LOGunModel
{
	/**
	 * Builds the model under Parent with its barrel along +X and up along +Z, scaled so it is LengthCm long.
	 * Returns nullptr if the files are missing. OutMuzzle is the barrel tip and OutTop the height of the top
	 * (both in Parent's space, before Parent's own scale).
	 */
	UProceduralMeshComponent* Spawn(AActor* Owner, USceneComponent* Parent, const FString& Name, float LengthCm,
		FVector& OutMuzzle, float& OutTop);
}
