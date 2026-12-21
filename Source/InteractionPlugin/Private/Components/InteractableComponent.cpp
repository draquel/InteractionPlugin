#include "Components/InteractableComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

UInteractableComponent::UInteractableComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UInteractableComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UInteractableComponent, bIsEnabled);
}

void UInteractableComponent::SetPoint(USceneComponent* Component, FName Socket, FVector Offset)
{
	PointComponent = FComponentReference();
	PointComponent.OverrideComponent = Component;
	PointSocket = Socket;
	PointOffset = Offset;
}

FVector UInteractableComponent::GetInteractionLocation() const
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return FVector::ZeroVector;
	}
	// An empty component reference resolves to the owner's root, so ask it only when something is set in it.
	const bool bHasComponent = PointComponent.OverrideComponent.IsValid() || !PointComponent.ComponentProperty.IsNone()
		|| !PointComponent.PathToComponent.IsEmpty();
	if (const USceneComponent* Component = bHasComponent ? Cast<USceneComponent>(PointComponent.GetComponent(Owner)) : nullptr)
	{
		return Component->GetSocketTransform(PointSocket).TransformPosition(PointOffset);
	}
	if (!PointOffset.IsZero())
	{
		return Owner->GetActorTransform().TransformPosition(PointOffset);
	}
	// Nothing set: what a player looks at is the middle of the thing, and an origin at a hinge or a base corner is not.
	FBox Bounds(ForceInit);
	return GetOwnerCollidingBounds(Bounds) ? Bounds.GetCenter() : Owner->GetActorLocation();
}

bool UInteractableComponent::GetOwnerCollidingBounds(FBox& OutBounds) const
{
	const AActor* Owner = GetOwner();
	OutBounds = Owner ? Owner->GetComponentsBoundingBox(/*bNonColliding=*/false) : FBox(ForceInit);
	return OutBounds.IsValid != 0;
}

TArray<FInteractionOption> UInteractableComponent::GetInteractionOptions(AActor* Interactor) const
{
	if (!bIsEnabled)
	{
		return TArray<FInteractionOption>();
	}
	TArray<FInteractionOption> Options = InteractionOptions;
	if (OptionsModifier)
	{
		OptionsModifier(Interactor, Options);
	}
	return Options;
}

bool UInteractableComponent::GetOptionForKey(AActor* Interactor, bool bAlternateKey, FInteractionOption& OutOption) const
{
	for (const FInteractionOption& Option : GetInteractionOptions(Interactor))
	{
		if (Option.bAlternateKey == bAlternateKey)
		{
			OutOption = Option;
			return true;
		}
	}
	return false;
}

bool UInteractableComponent::ResolveOption(AActor* Interactor, FGameplayTag InteractionType, FInteractionOption& OutOption) const
{
	// No type is the first key's option: what the interact key would run.
	if (!InteractionType.IsValid())
	{
		return GetOptionForKey(Interactor, /*bAlternateKey=*/false, OutOption);
	}
	for (const FInteractionOption& Option : GetInteractionOptions(Interactor))
	{
		if (Option.InteractionType == InteractionType)
		{
			OutOption = Option;
			return true;
		}
	}
	return false;
}

void UInteractableComponent::SetStatusText(const FText& Text)
{
	if (Text.ToString().Equals(StatusText.ToString(), ESearchCase::CaseSensitive))
	{
		return;
	}
	StatusText = Text;
	NotifyOptionsChanged();
}

FText UInteractableComponent::GetStatusTextFor(AActor* Interactor) const
{
	FText Line = StatusText;
	if (StatusModifier)
	{
		StatusModifier(Interactor, Line);
	}
	return Line;
}

void UInteractableComponent::NotifyOptionsChanged()
{
	OnOptionsChanged.Broadcast(this);
}

bool UInteractableComponent::CanInteract(AActor* Interactor, const FInteractionContext& Context) const
{
	if (!bIsEnabled || Interactor == nullptr)
	{
		return false;
	}
	return !CanInteractHandler || CanInteractHandler(Interactor, Context);
}

EInteractionResult UInteractableComponent::Interact(AActor* Interactor, FGameplayTag InteractionType)
{
	if (!bIsEnabled || !Interactor)
	{
		return EInteractionResult::NotAllowed;
	}

	// The option must be one the point offers this interactor (its options modifier may withhold one from the fixed
	// list); no type is the first key's.
	FInteractionOption Option;
	if (!ResolveOption(Interactor, InteractionType, Option))
	{
		return EInteractionResult::Failed;
	}
	const FGameplayTag ResolvedType = Option.InteractionType;

	// Use handler if set, otherwise succeed
	EInteractionResult Result = EInteractionResult::Success;
	if (InteractionHandler)
	{
		Result = InteractionHandler(Interactor, ResolvedType);
	}

	if (Result == EInteractionResult::Success)
	{
		OnInteractionTriggered.Broadcast(Interactor, ResolvedType);
	}

	return Result;
}

void UInteractableComponent::Enable()
{
	if (!bIsEnabled)
	{
		bIsEnabled = true;
		OnStatusChanged.Broadcast(true);
	}
}

void UInteractableComponent::Disable()
{
	if (bIsEnabled)
	{
		bIsEnabled = false;
		OnStatusChanged.Broadcast(false);
	}
}

void UInteractableComponent::SetEnabled(bool bEnabled)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	if (bEnabled)
	{
		Enable();
	}
	else
	{
		Disable();
	}
}
