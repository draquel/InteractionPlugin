#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Types/CGFInteractionTypes.h"
#include "Types/CGFCommonEnums.h"
#include "Interfaces/CGFInteractableInterface.h"
#include "InteractableComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnInteractableStatusChanged, bool, bEnabled);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnInteractionTriggered, AActor*, Interactor, FGameplayTag, InteractionType);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnInteractionOptionsChanged, UInteractableComponent*, Interactable);

/**
 * One interaction point on the owning actor: its options, its enabled state, its place and what happens when it is used.
 * An actor may carry several (a door for each seat of a vehicle); the interaction system chooses among points, and each
 * is requested, validated and answered by itself. Fires delegates when interactions occur.
 */
UCLASS(BlueprintType, ClassGroup = "Interaction", meta = (BlueprintSpawnableComponent))
class INTERACTIONPLUGIN_API UInteractableComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UInteractableComponent();

	// -----------------------------------------------------------------------
	// Configuration
	// -----------------------------------------------------------------------

	/** Whether this interactable is active and visible to detection. Replicated: set it on the server (SetEnabled, Enable, Disable). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Interactable|Config")
	bool bIsEnabled = true;

	/** Available interaction options for this interactable */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interactable|Config")
	TArray<FInteractionOption> InteractionOptions;

	/** Priority for scoring — higher values are preferred by the detection system */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interactable|Config")
	int32 InteractionPriority = 0;

	// -----------------------------------------------------------------------
	// The point's place. Not replicated: set it the same way on every machine (a constructor, or SetPoint on each).
	// -----------------------------------------------------------------------

	/**
	 * A scene component of the owner that the point rides on (a door's mesh, a seat's marker). With none set the point is
	 * at PointOffset in the actor's space, or, with no offset either, at the centre of the owner's colliding bounds.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interactable|Point", meta = (UseComponentPicker, AllowedClasses = "/Script/Engine.SceneComponent"))
	FComponentReference PointComponent;

	/** A socket or bone on PointComponent. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interactable|Point")
	FName PointSocket;

	/** An offset in PointComponent's (or its socket's) space; in the actor's space when no component is set. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interactable|Point")
	FVector PointOffset = FVector::ZeroVector;

	/**
	 * Set the point's place from code. Call it on every machine: the place does not replicate.
	 * @param Component A scene component of the owner to ride on, or null for the actor's space
	 * @param Socket    A socket or bone on Component
	 * @param Offset    An offset in the component's (or the socket's) space, or the actor's when Component is null
	 */
	UFUNCTION(BlueprintCallable, Category = "Interactable|Point")
	void SetPoint(USceneComponent* Component, FName Socket = NAME_None, FVector Offset = FVector::ZeroVector);

	/**
	 * The point's place in the world, read live: what the player aims at, and what both machines measure the range to.
	 * @return PointComponent's (socket's) transform applied to PointOffset; with no component, the actor's transform
	 *         applied to PointOffset; with no offset either, the centre of the owner's colliding bounds (the owner's
	 *         origin when it has no colliding component)
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Interactable|Point")
	FVector GetInteractionLocation() const;

	/**
	 * The bounds of the owner's registered components that have collision enabled.
	 * @param OutBounds The bounds; invalid when the function returns false
	 * @return False when the owner has no colliding component
	 */
	UFUNCTION(BlueprintCallable, Category = "Interactable|Point")
	bool GetOwnerCollidingBounds(FBox& OutBounds) const;

	// -----------------------------------------------------------------------
	// API
	// -----------------------------------------------------------------------

	UFUNCTION(BlueprintCallable, Category = "Interactable")
	TArray<FInteractionOption> GetInteractionOptions(AActor* Interactor) const;

	UFUNCTION(BlueprintCallable, Category = "Interactable")
	bool CanInteract(AActor* Interactor, const FInteractionContext& Context) const;

	UFUNCTION(BlueprintCallable, Category = "Interactable")
	EInteractionResult Interact(AActor* Interactor, FGameplayTag InteractionType);

	UFUNCTION(BlueprintCallable, Category = "Interactable")
	void Enable();

	UFUNCTION(BlueprintCallable, Category = "Interactable")
	void Disable();

	/** Enable or disable on the authority only (the replicated flag reaches clients); a no-op elsewhere. */
	UFUNCTION(BlueprintCallable, Category = "Interaction|Interactable")
	void SetEnabled(bool bEnabled);

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Interactable")
	bool IsEnabled() const { return bIsEnabled; }

	/**
	 * Tell listeners the options (or their text) changed -- e.g. a torch was lit. An interactor that has this as its
	 * current target refreshes its prompt. Call on every machine that shows prompts.
	 */
	UFUNCTION(BlueprintCallable, Category = "Interactable")
	void NotifyOptionsChanged();

	// -----------------------------------------------------------------------
	// Events
	// -----------------------------------------------------------------------

	UPROPERTY(BlueprintAssignable, Category = "Interactable|Events")
	FOnInteractableStatusChanged OnStatusChanged;

	UPROPERTY(BlueprintAssignable, Category = "Interactable|Events")
	FOnInteractionTriggered OnInteractionTriggered;

	/** Fired by NotifyOptionsChanged(). */
	UPROPERTY(BlueprintAssignable, Category = "Interactable|Events")
	FOnInteractionOptionsChanged OnOptionsChanged;

	// -----------------------------------------------------------------------
	// Interaction handler — set by owning code (e.g. AWorldItem)
	// -----------------------------------------------------------------------

	/** Optional C++ callback invoked when Interact() succeeds. Set by the owning actor. */
	TFunction<EInteractionResult(AActor* Interactor, FGameplayTag InteractionType)> InteractionHandler;

	/**
	 * Optional C++ hook that refuses one interactor (a seat that is taken, a door only its owner opens). CanInteract()
	 * asks it after its own checks, on every machine that asks: the client's detection (a refused point is no target and
	 * shows no prompt) and both machines' request check (NotAllowed). Set by the owning actor.
	 */
	TFunction<bool(AActor* Interactor, const FInteractionContext& Context)> CanInteractHandler;

	/**
	 * Optional C++ hook that tailors the options to one interactor (e.g. "Light torch" only for someone carrying a
	 * flame). Applied by GetInteractionOptions() to a copy of InteractionOptions. Set by the owning actor.
	 */
	TFunction<void(AActor* Interactor, TArray<FInteractionOption>& InOutOptions)> OptionsModifier;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
};
