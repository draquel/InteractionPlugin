// Copyright Daniel Raquel. All Rights Reserved.

#include "Testing/InteractionTestSource.h"
#include "Components/InteractionComponent.h"

UActorComponent* AInteractionTestSource::GetInteractionComponent_Implementation() const
{
	return FindComponentByClass<UInteractionComponent>();
}
