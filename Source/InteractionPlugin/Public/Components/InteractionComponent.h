#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Types/CGFCommonEnums.h"
#include "Types/CGFInteractionTypes.h"
#include "Types/InteractionTargeting.h"
#include "InteractionComponent.generated.h"

class AController;
class APawn;
class UInteractableComponent;
class UInteractionDetectionStrategy;

/**
 * Channeled interaction state
 */
UENUM(BlueprintType)
enum class EChanneledState : uint8
{
	Idle,
	Channeling,
	Completed,
	Cancelled
};

/**
 * Drives interaction detection, targeting and execution. Attach to the player pawn. What it targets and requests is an
 * interaction point (one UInteractableComponent; an actor may carry several): among the points in reach, the one nearest
 * the centre of the view (D296). Detection runs on the local client only; interactions are server-authoritative via RPCs.
 */
UCLASS(BlueprintType, ClassGroup = "Interaction", meta = (BlueprintSpawnableComponent))
class INTERACTIONPLUGIN_API UInteractionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UInteractionComponent();

	// -----------------------------------------------------------------------
	// Configuration
	// -----------------------------------------------------------------------

	/** Maximum detection and interaction range, from the owner to a point's place */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Config")
	float InteractionRange = 1000.0f;

	/** Seconds between detection ticks */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Config")
	float DetectionTickRate = 0.1f;

	/** Detection strategy — determines how candidates are found */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Instanced, Category = "Interaction|Config")
	TObjectPtr<UInteractionDetectionStrategy> DetectionStrategy;

	/** The numbers of the aim-first choice among the points in reach: the cone, the close reach, the stick margins, the sight slack */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Targeting")
	FInteractionTargetingSettings Targeting;

	/** How far the player can move before a channeled interaction is cancelled */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Channeling")
	float CancelMoveThreshold = 50.0f;

	/**
	 * How long a client holds a finished channel at full progress for the server's result before it gives up and
	 * cancels (the request or the answer was lost: the owner is not this connection's, say)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Channeling", meta = (ClampMin = "0"))
	float ChannelResultTimeout = 2.0f;

	// -----------------------------------------------------------------------
	// State (read-only from Blueprint)
	// -----------------------------------------------------------------------

	/** The points in reach as of the last detection pass: enabled, allowing this interactor, within range, and seen */
	UPROPERTY(BlueprintReadOnly, Category = "Interaction|State")
	TArray<TObjectPtr<UInteractableComponent>> NearbyInteractables;

	/** The point the interact key would use: the choice among NearbyInteractables */
	UPROPERTY(BlueprintReadOnly, Category = "Interaction|State")
	TWeakObjectPtr<UInteractableComponent> CurrentBestTarget;

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|State")
	EChanneledState ChanneledState = EChanneledState::Idle;

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|State")
	float ChanneledProgress = 0.0f;

	// -----------------------------------------------------------------------
	// Interaction API
	// -----------------------------------------------------------------------

	/** Attempt an instant interaction with the current best target */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	EInteractionResult TryInteract(FGameplayTag InteractionType);

	/**
	 * What a point offers this interactor on one interact key.
	 * @param Point      The point
	 * @param bAlternate The alternate key, not the first
	 * @param OutOption  The option, when there is one
	 * @return False with no point, or when it offers this interactor nothing on that key
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	bool GetOfferedOption(const UInteractableComponent* Point, bool bAlternate, FInteractionOption& OutOption) const;

	/**
	 * An interact key went down: use the option the current target offers on that key. A hold option starts a hold of
	 * its HoldDuration, which ReleaseInteract ends and which starts again each time it completes when the option repeats
	 * (bRepeatWhileHeld), the key is still down and the target is still the point the key went down on; any other
	 * option runs at once. Call it on the machine that owns the interactor.
	 * @param bAlternate The alternate key, not the first
	 * @return As TryInteractWithPoint for an option that runs at once; as StartChanneledInteraction for a hold; Failed,
	 *         with nothing sent to the server, when there is no target or it offers nothing on that key
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	EInteractionResult PressInteract(bool bAlternate);

	/**
	 * An interact key came up: the hold that key started is cancelled, and no other starts. A client whose hold has run
	 * its time and waits for the server's answer keeps waiting: the server has completed it or is about to.
	 * @param bAlternate The alternate key, not the first
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void ReleaseInteract(bool bAlternate);

	/**
	 * Attempt an instant interaction with one point: the request check, then the interaction (here with authority, else
	 * a request to the server).
	 * @param Point           The point
	 * @param InteractionType One of the options it offers this interactor (invalid = the first key's)
	 * @return Success or the handler's result with authority; InProgress when the request went to the server; Failed when
	 *         the check refused (no point, out of range, disabled, not allowed), the point does not offer this
	 *         interactor that option, or the option takes a hold (a hold runs through PressInteract or
	 *         StartChanneledInteraction, which the server times; the server refuses a request for one the same way).
	 *         Nothing is sent to the server then
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	EInteractionResult TryInteractWithPoint(UInteractableComponent* Point, FGameplayTag InteractionType);

	/**
	 * Attempt an instant interaction with an actor, for scripts and server code that name an actor: the point FindPointOn
	 * gives, then TryInteractWithPoint. No cone, no sight and no close reach apply; the request check does.
	 * @param TargetActor     The actor
	 * @param InteractionType One of the options the point offers (invalid = its first)
	 * @return As TryInteractWithPoint; Failed when the actor has no enabled point
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	EInteractionResult TryInteractWith(AActor* TargetActor, FGameplayTag InteractionType);

	/**
	 * The point of an actor a request by actor uses.
	 * @param TargetActor The actor
	 * @return Among its enabled points that the request check allows here (within range, CanInteract), the one with the
	 *         smallest angle from this interactor's view (ties: the nearer, then the name); when the check allows none,
	 *         the same choice among its enabled points, so the request is refused; null when it has no enabled point.
	 *         The view is the player's camera as it stood at its last update: a caller that has just turned the view and
	 *         means one point names it with TryInteractWithPoint
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	UInteractableComponent* FindPointOn(AActor* TargetActor) const;

	/** @return The current target's owner, or null */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Interaction")
	AActor* GetCurrentTargetActor() const;

	/**
	 * Run one detection pass now (the timer runs the same pass): after a teleport, or from a test or a script. Does
	 * nothing for a pawn another machine controls: the server never detects.
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void RefreshDetection();

	/**
	 * Start a channeled interaction. The server runs the channel and completes it (the interactable's Interact runs there
	 * only); the owning client runs a copy for OnChanneledProgress and finishes when the server's result arrives (G92).
	 * @param Point           The point
	 * @param InteractionType One of the options it offers (invalid = its first)
	 * @param Duration        Seconds to channel; an option with bRequiresHold is never shorter than its HoldDuration
	 * @return InProgress when the channel started; Failed (already channeling, no point, no such option, no duration),
	 *         OutOfRange or NotAllowed (the interactable refuses) otherwise
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	EInteractionResult StartChanneledInteraction(UInteractableComponent* Point, FGameplayTag InteractionType, float Duration);

	/** Cancel an in-progress channeled interaction */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void CancelChanneledInteraction();

	// -----------------------------------------------------------------------
	// Targeting
	// -----------------------------------------------------------------------

	/**
	 * Score a point in reach; higher is better. The score orders the points inside the aim cone and nothing else (the
	 * cone tests the angle itself, and nearness decides when the cone is empty). Overridable: a game may prefer quest
	 * objects. Default: InteractionTargeting::DefaultScore, the point's angle off the view's centre with
	 * Targeting.PriorityDegrees taken off for each step of its InteractionPriority, negated.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = "Interaction|Targeting")
	float ScoreCandidate(UInteractableComponent* Point) const;

	/**
	 * Whether the world stands between this interactor and a point: a trace on the Visibility channel from the pawn's
	 * view location (the owner's location for an owner that is no pawn) to the point's place. The interactor, what is
	 * attached to it and the point's owner are ignored; a pawn or an actor with an interactable in the way is passed
	 * through; any other blocking hit hides the point unless it lies within Targeting.SightSlack of the point's owner's
	 * colliding bounds (of the point, for an owner with none). Part of choosing a target on the client only: the request
	 * check has no sight rule.
	 * @param Point The point
	 * @return True when nothing hides it
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction|Targeting")
	bool CanSeePoint(const UInteractableComponent* Point) const;

	/**
	 * The view the choice measures angles from.
	 * @param OutLocation  The player's camera location; the owner's location with no player
	 * @param OutDirection The camera's direction; the owner's forward vector with no player
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction|Targeting")
	void GetTargetingView(FVector& OutLocation, FVector& OutDirection) const;

	// -----------------------------------------------------------------------
	// Events
	// -----------------------------------------------------------------------

	UPROPERTY(BlueprintAssignable, Category = "Interaction|Events")
	FOnInteractableFound OnInteractableFound;

	UPROPERTY(BlueprintAssignable, Category = "Interaction|Events")
	FOnInteractableLost OnInteractableLost;

	UPROPERTY(BlueprintAssignable, Category = "Interaction|Events")
	FOnInteractionStarted OnInteractionStarted;

	UPROPERTY(BlueprintAssignable, Category = "Interaction|Events")
	FOnInteractionCompleted OnInteractionCompleted;

	UPROPERTY(BlueprintAssignable, Category = "Interaction|Events")
	FOnInteractionFailed OnInteractionFailed;

	UPROPERTY(BlueprintAssignable, Category = "Interaction|Events")
	FOnChanneledInteractionProgress OnChanneledProgress;

	/**
	 * Re-announce the current target (OnInteractableFound) so prompts rebuild their text. Call when the interactor's
	 * own state changes what the target offers -- e.g. it lit or put out the torch it carries.
	 */
	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void RefreshCurrentTarget();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	// -----------------------------------------------------------------------
	// Detection
	// -----------------------------------------------------------------------

	void TickDetection();
	FTimerHandle DetectionTimerHandle;

	/**
	 * Run detection exactly while the owning pawn is locally controlled. Checked at BeginPlay AND on every
	 * controller change: a respawned pawn is spawned (BeginPlay) before the game mode possesses it, so a
	 * BeginPlay-only check left every pawn after the first without detection — no prompt, nothing to interact with.
	 */
	void UpdateDetectionActive();

	UFUNCTION()
	void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	/**
	 * Make Target the current best target: unhook the previous target's options-changed event, hook the new one's,
	 * and broadcast lost / found. Null clears the target. A previous target that was destroyed is lost with no point.
	 */
	void SetBestTarget(UInteractableComponent* Target);

	/**
	 * The sight rule (CanSeePoint is its public form).
	 * @param Point        The point
	 * @param OutBlockedAt Where the world blocked the trace, when it did; may be null
	 * @return True when nothing hides the point
	 */
	bool TraceSight(const UInteractableComponent* Point, FVector* OutBlockedAt) const;

	/** Where the sight traces start: the pawn's view location; the owner's location for an owner that is no pawn. */
	FVector GetSightOrigin() const;

	/** There was a target at the last SetBestTarget: tells a target that was destroyed (the weak pointer went null) from none. */
	bool bHasTarget = false;

	/** The current target's options changed (its text, its enabled state): re-announce it so prompts refresh. */
	UFUNCTION()
	void HandleTargetOptionsChanged(UInteractableComponent* Interactable);

	/** The interactable component whose OnOptionsChanged is hooked (the current target's). */
	TWeakObjectPtr<UInteractableComponent> HookedTargetInteractable;

	/**
	 * What a point offers the owner now, as text: its status line for the owner and, per interact key, the option's
	 * type, text and hold. Two that are equal draw the same prompt.
	 */
	FString DescribeOffer(const UInteractableComponent* Point) const;

	/**
	 * The current target's offer when it was last announced (OnInteractableFound). What a point offers can depend on
	 * the owner (what they carry) or on the world around it, which the point is never told about: each detection pass
	 * compares, and announces the target again when the offer has changed.
	 */
	FString AnnouncedOffer;

	// -----------------------------------------------------------------------
	// Channeled interaction state
	// -----------------------------------------------------------------------

	TWeakObjectPtr<UInteractableComponent> ChanneledTarget;
	FGameplayTag ChanneledInteractionType;
	float ChanneledDuration = 0.0f;
	float ChanneledElapsed = 0.0f;
	FVector ChanneledStartLocation = FVector::ZeroVector;

	/** The hold an interact key started on this machine (PressInteract), while it runs or may start again. */
	struct FKeyHold
	{
		bool bActive = false;
		bool bAlternate = false;
		TWeakObjectPtr<UInteractableComponent> Point;
		FGameplayTag InteractionType;
	};
	FKeyHold KeyHold;

	/** Whether an option takes a hold: it says so and gives a time. Such an option never runs at once. */
	static bool IsHold(const FInteractionOption& Option);

	/**
	 * A channel ended on the owning machine with a result: when it is the key's hold, the option repeats, the result is
	 * Success and the target is still its point, start it again; otherwise the key's hold is over.
	 */
	void ContinueKeyHold(UInteractableComponent* Point, FGameplayTag InteractionType, EInteractionResult Result);

	void TickChanneling(float DeltaTime);
	/** Authority: run the interactable's Interact, broadcast, and tell a remote owner the result. */
	void CompleteChanneledInteraction();
	/** Enter the Channeling state (both machines) and make sure the component ticks. */
	void BeginChannel(UInteractableComponent* Point, FGameplayTag InteractionType, float Duration);
	/** Back to Idle with no target and no progress. */
	void EndChannel();

	/**
	 * The channel length for an option: the requested Duration, never shorter than the option's HoldDuration when it
	 * requires a hold, so a client cannot shorten a hold. Both machines use it.
	 * @return The duration, or 0 when the point does not offer this interactor the option (or there is no point or no
	 *         duration)
	 */
	float ResolveChannelDuration(const UInteractableComponent* Point, FGameplayTag InteractionType, float Duration) const;

	/** The owner is a pawn or controller driven from another machine: results go to it by ClientRPC_InteractionResult. */
	bool IsRemotelyControlled() const;

	// -----------------------------------------------------------------------
	// Server RPCs
	// -----------------------------------------------------------------------

	// A point that does not resolve on the receiving machine arrives as null: the request is refused as Failed.

	UFUNCTION(Server, Reliable)
	void ServerRPC_RequestInteract(UInteractableComponent* Point, FGameplayTag InteractionType);

	UFUNCTION(Server, Reliable)
	void ServerRPC_StartChanneledInteraction(UInteractableComponent* Point, FGameplayTag InteractionType, float Duration);

	UFUNCTION(Server, Reliable)
	void ServerRPC_CancelChanneledInteraction();

	// -----------------------------------------------------------------------
	// Client RPCs
	// -----------------------------------------------------------------------

	UFUNCTION(Client, Reliable)
	void ClientRPC_InteractionResult(UInteractableComponent* Point, FGameplayTag InteractionType, EInteractionResult Result);

	// -----------------------------------------------------------------------
	// Validation helpers (shared client/server)
	// -----------------------------------------------------------------------

	/**
	 * The one interaction predicate (D-CR16): the client's pre-check (RangeTolerance 1) and both server RPCs (1.1, for
	 * latency) run it. The point resolves, its place is within range of the owner, it is enabled, and its CanInteract
	 * allows the interactor. Sight, the cone and the close reach are no part of it: they choose a target on the client.
	 * @return Success; Failed (no point, or it is disabled), OutOfRange, NotAllowed
	 */
	EInteractionResult CheckInteraction(const UInteractableComponent* Point, FGameplayTag InteractionType, float RangeTolerance = 1.0f) const;

	/** Build the interaction context for a point: its owner, its place and the distance to it. */
	FInteractionContext MakeContext(const UInteractableComponent* Point, FGameplayTag InteractionType) const;
};
