#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Types/CGFCommonEnums.h"
#include "Types/CGFInteractionTypes.h"
#include "InteractionEventRecorder.generated.h"

class UInteractionComponent;

/**
 * Test support: records what an interaction component's events said. The events are dynamic delegates, which only a
 * reflected function can receive, so the automation tests listen through this object.
 */
UCLASS()
class UInteractionEventRecorder : public UObject
{
	GENERATED_BODY()

public:
	/** Bind every handler below to Source's events. */
	void Listen(UInteractionComponent* Source);

	/** The points OnInteractableFound carried, in order. */
	TArray<TWeakObjectPtr<UActorComponent>> Found;

	/** The points OnInteractableLost carried, in order (a null entry for a lost event with no point). */
	TArray<TWeakObjectPtr<UActorComponent>> Lost;

	/** How many lost events carried no point (the target was destroyed). */
	int32 LostWithoutPoint = 0;

	/** The results OnInteractionCompleted carried. */
	TArray<EInteractionResult> Completed;

	/** The results OnInteractionFailed carried. */
	TArray<EInteractionResult> Failed;

	/** The interaction types OnInteractionFailed carried, one per entry of Failed. */
	TArray<FGameplayTag> FailedTypes;

	/** How many times OnInteractionStarted fired. */
	int32 Started = 0;

	UFUNCTION()
	void HandleStarted(const FInteractionContext& Context);

	UFUNCTION()
	void HandleFound(UActorComponent* InteractionPoint);

	UFUNCTION()
	void HandleLost(UActorComponent* InteractionPoint);

	UFUNCTION()
	void HandleCompleted(const FInteractionContext& Context, EInteractionResult Result);

	UFUNCTION()
	void HandleFailed(const FInteractionContext& Context, EInteractionResult Result);
};
