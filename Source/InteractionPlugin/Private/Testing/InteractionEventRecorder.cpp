#include "Testing/InteractionEventRecorder.h"
#include "Components/InteractionComponent.h"

void UInteractionEventRecorder::Listen(UInteractionComponent* Source)
{
	if (!Source)
	{
		return;
	}
	Source->OnInteractableFound.AddDynamic(this, &UInteractionEventRecorder::HandleFound);
	Source->OnInteractableLost.AddDynamic(this, &UInteractionEventRecorder::HandleLost);
	Source->OnInteractionCompleted.AddDynamic(this, &UInteractionEventRecorder::HandleCompleted);
	Source->OnInteractionFailed.AddDynamic(this, &UInteractionEventRecorder::HandleFailed);
	Source->OnInteractionStarted.AddDynamic(this, &UInteractionEventRecorder::HandleStarted);
}

void UInteractionEventRecorder::HandleStarted(const FInteractionContext& Context)
{
	++Started;
}

void UInteractionEventRecorder::HandleFound(UActorComponent* InteractionPoint)
{
	Found.Add(InteractionPoint);
}

void UInteractionEventRecorder::HandleLost(UActorComponent* InteractionPoint)
{
	Lost.Add(InteractionPoint);
	if (!InteractionPoint)
	{
		++LostWithoutPoint;
	}
}

void UInteractionEventRecorder::HandleCompleted(const FInteractionContext& Context, EInteractionResult Result)
{
	Completed.Add(Result);
}

void UInteractionEventRecorder::HandleFailed(const FInteractionContext& Context, EInteractionResult Result)
{
	Failed.Add(Result);
	FailedTypes.Add(Context.InteractionType);
}
