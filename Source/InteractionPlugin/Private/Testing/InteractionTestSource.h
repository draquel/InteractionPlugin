// Copyright Daniel Raquel. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interfaces/CGFInteractionSourceInterface.h"
#include "InteractionTestSource.generated.h"

/**
 * Test support: an interactor's owner that answers for itself whether it may interact now
 * (ICGFInteractionSourceInterface::IsInteractionRefused), as a seated or a stunned character would.
 */
UCLASS(NotPlaceable)
class AInteractionTestSource : public AActor, public ICGFInteractionSourceInterface
{
	GENERATED_BODY()

public:
	/** What this owner answers: off, every request of its interaction component is refused. */
	bool bMayInteract = true;

	virtual UActorComponent* GetInteractionComponent_Implementation() const override;
	virtual bool IsInteractionRefused_Implementation() const override { return !bMayInteract; }
};
