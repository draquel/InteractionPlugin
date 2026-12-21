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

	/**
	 * What the point offers one interactor: InteractionOptions as OptionsModifier leaves them; nothing while disabled.
	 * A request, on either machine, is for one of these.
	 */
	UFUNCTION(BlueprintCallable, Category = "Interactable")
	TArray<FInteractionOption> GetInteractionOptions(AActor* Interactor) const;

	/**
	 * The option the point offers an interactor on one interact key: the first in the offered list on that key.
	 * @param Interactor    Who asks
	 * @param bAlternateKey The alternate key, not the first
	 * @param OutOption     The option, when there is one
	 * @return False when nothing is offered on that key
	 */
	UFUNCTION(BlueprintCallable, Category = "Interactable")
	bool GetOptionForKey(AActor* Interactor, bool bAlternateKey, FInteractionOption& OutOption) const;

	/**
	 * The option a request for a type means, among what the point offers the interactor.
	 * @param Interactor      Who asks
	 * @param InteractionType The type asked for; invalid = the first key's option
	 * @param OutOption       The option, when there is one
	 * @return False when the point does not offer this interactor that option
	 */
	UFUNCTION(BlueprintCallable, Category = "Interactable")
	bool ResolveOption(AActor* Interactor, FGameplayTag InteractionType, FInteractionOption& OutOption) const;

	UFUNCTION(BlueprintCallable, Category = "Interactable")
	bool CanInteract(AActor* Interactor, const FInteractionContext& Context) const;

	/**
	 * Run an option for an interactor: the handler, then OnInteractionTriggered when it answers Success.
	 * @param Interactor      Who interacts
	 * @param InteractionType One of the options the point offers this interactor (invalid = the first key's)
	 * @return The handler's answer (Success with none); NotAllowed while disabled or with no interactor; Failed when the
	 *         point does not offer this interactor that option
	 */
	UFUNCTION(BlueprintCallable, Category = "Interactable")
	EInteractionResult Interact(AActor* Interactor, FGameplayTag InteractionType);

	/**
	 * Set the line the prompt shows above the point's options ("Fuel  12 of 55 L"). Not replicated: each machine that
	 * shows prompts sets it from state it already has. A change fires OnOptionsChanged; the same text again does not.
	 * @param Text The line; empty for none
	 */
	UFUNCTION(BlueprintCallable, Category = "Interactable")
	void SetStatusText(const FText& Text);

	/** @return The line SetStatusText set; empty by default */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Interactable")
	FText GetStatusText() const { return StatusText; }

	/**
	 * The status line as one interactor reads it: the point's own line as StatusModifier leaves it for them (a fuel cap
	 * adds "needs a fuel can" for somebody who carries none). The prompt shows this.
	 * @param Interactor Who reads it; may be null
	 * @return The line; the point's own with no modifier
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Interactable")
	FText GetStatusTextFor(AActor* Interactor) const;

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

	/**
	 * Optional C++ hook that tailors the status line to one interactor: what GetStatusTextFor() answers, starting from
	 * the point's own line. Like the options it is read on every machine that shows prompts, from state that machine
	 * has; an interactor whose target it is follows the result (its prompt is rebuilt when the line changes for it).
	 * Set by the owning actor.
	 */
	TFunction<void(AActor* Interactor, FText& InOutStatus)> StatusModifier;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	/** The prompt's line about the point's state (SetStatusText). */
	FText StatusText;
};
