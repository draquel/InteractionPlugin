#include "Components/InteractionComponent.h"
#include "InteractionPlugin.h"
#include "InteractionDebug.h"
#include "Components/InteractableComponent.h"
#include "Detection/InteractionDetectionStrategy.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Interfaces/CGFInteractionSourceInterface.h"
#include "Camera/PlayerCameraManager.h"
#include "TimerManager.h"
#include "ProfilingDebugging/CsvProfiler.h"

// A CSV profile's column InteractionPlugin/GameThread/Detection: the detection passes' time in each frame, in ms (G522).
CSV_DEFINE_CATEGORY(InteractionPlugin, true);

UInteractionComponent::UInteractionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

void UInteractionComponent::BeginPlay()
{
	Super::BeginPlay();

	// Detection only runs on the locally controlled client. The pawn may not be possessed yet (respawns are
	// spawned first, possessed after), so follow controller changes instead of deciding once here.
	if (APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		Pawn->ReceiveControllerChangedDelegate.AddDynamic(this, &UInteractionComponent::HandleControllerChanged);
	}
	UpdateDetectionActive();
}

void UInteractionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UInteractionComponent::HandleControllerChanged);
	}
	if (UInteractableComponent* Hooked = HookedTargetInteractable.Get())
	{
		Hooked->OnOptionsChanged.RemoveDynamic(this, &UInteractionComponent::HandleTargetOptionsChanged);
	}
	HookedTargetInteractable.Reset();
	// The world can already be gone when an orphaned component ends play (test harnesses tearing down a world).
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DetectionTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void UInteractionComponent::HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	UpdateDetectionActive();
}

void UInteractionComponent::UpdateDetectionActive()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const bool bWantDetection = Pawn && Pawn->IsLocallyControlled() && DetectionStrategy;
	FTimerManager& Timers = World->GetTimerManager();
	const bool bDetecting = Timers.IsTimerActive(DetectionTimerHandle);

	if (bWantDetection && !bDetecting)
	{
		Timers.SetTimer(DetectionTimerHandle, this, &UInteractionComponent::TickDetection, DetectionTickRate, true);
		// Enable tick for channeled interaction updates
		PrimaryComponentTick.SetTickFunctionEnable(true);
	}
	else if (!bWantDetection && bDetecting)
	{
		Timers.ClearTimer(DetectionTimerHandle);
		NearbyInteractables.Reset();
		SetBestTarget(nullptr);
		if (ChanneledState != EChanneledState::Channeling)
		{
			PrimaryComponentTick.SetTickFunctionEnable(false);
		}
	}
}

void UInteractionComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (ChanneledState == EChanneledState::Channeling)
	{
		TickChanneling(DeltaTime);
	}
}

// ===========================================================================
// Detection
// ===========================================================================

void UInteractionComponent::RefreshDetection()
{
	// The server never detects for a player on another machine.
	if (!IsRemotelyControlled())
	{
		TickDetection();
	}
}

void UInteractionComponent::TickDetection()
{
	CSV_SCOPED_TIMING_STAT(InteractionPlugin, Detection);
	AActor* Owner = GetOwner();
	if (!DetectionStrategy || !Owner)
	{
		return;
	}
	// An owner that refuses every interaction now (a seated character) is offered nothing: no target, so no prompt for
	// what a request would be refused (CheckInteraction's fifth test).
	if (Owner->Implements<UCGFInteractionSourceInterface>() && ICGFInteractionSourceInterface::Execute_IsInteractionRefused(Owner))
	{
		NearbyInteractables.Reset();
		SetBestTarget(nullptr);
		return;
	}

	// 1. The actors the strategy finds
	TArray<AActor*> Actors;
	DetectionStrategy->DetectInteractables(Owner, InteractionRange, Actors);

	// 2. Their points in reach: enabled, allowing this interactor, within range of the owner, and seen
	FVector ViewLocation;
	FVector ViewDirection;
	GetTargetingView(ViewLocation, ViewDirection);
	const FVector OwnerLocation = Owner->GetActorLocation();

#if !UE_BUILD_SHIPPING
	const bool bDraw = InteractionDebug::IsDrawing();
	TArray<InteractionDebug::FPointRecord> DebugPoints;
#endif

	NearbyInteractables.Reset();
	TArray<FInteractionCandidate> Candidates;
	TInlineComponentArray<UInteractableComponent*> Points;
	for (AActor* Actor : Actors)
	{
		if (!IsValid(Actor))
		{
			continue;
		}
		Actor->GetComponents(Points);
		for (UInteractableComponent* Point : Points)
		{
			const FVector Place = Point->GetInteractionLocation();
			const float Distance = static_cast<float>(FVector::Dist(OwnerLocation, Place));
			const float Angle = InteractionTargeting::AngleTo(ViewLocation, ViewDirection, Place);
			const bool bWithinRange = Point->IsEnabled() && Distance <= InteractionRange
				&& Point->CanInteract(Owner, MakeContext(Point, FGameplayTag()));
			FVector BlockedAt = FVector::ZeroVector;
			const bool bSeen = bWithinRange && TraceSight(Point, &BlockedAt);
#if !UE_BUILD_SHIPPING
			if (bDraw)
			{
				InteractionDebug::FPointRecord& Record = DebugPoints.AddDefaulted_GetRef();
				Record.Point = Point;
				Record.Place = Place;
				Record.AngleDegrees = Angle;
				Record.Distance = Distance;
				Record.bWithinRange = bWithinRange;
				Record.bSeen = bSeen;
				Record.BlockedAt = BlockedAt;
			}
#endif
			if (!bSeen)
			{
				continue;
			}
			NearbyInteractables.Add(Point);
			FInteractionCandidate& Candidate = Candidates.AddDefaulted_GetRef();
			Candidate.Point = Point;
			Candidate.AngleDegrees = Angle;
			Candidate.Distance = Distance;
			Candidate.Score = ScoreCandidate(Point);
			Candidate.SortKey = Point->GetPathName();
		}
	}

	// 3. The choice: the point nearest the centre of the view, else the nearest within arm's reach
	UInteractableComponent* Current = CurrentBestTarget.Get();
	const int32 Chosen = InteractionTargeting::Choose(Candidates, Current, Targeting);
	UInteractableComponent* Best = Candidates.IsValidIndex(Chosen) ? Candidates[Chosen].Point : nullptr;

	// 4. Events on a change; a target that was destroyed (bHasTarget with no object left) is a change too
	if (Best != Current || (bHasTarget && !Current))
	{
		SetBestTarget(Best);
	}
	else if (Best)
	{
		// The same target, offering this owner something else now (a can they carry was emptied): announced again, so
		// the prompt is rebuilt.
		FString Offer = DescribeOffer(Best);
		if (Offer != AnnouncedOffer)
		{
			AnnouncedOffer = MoveTemp(Offer);
			OnInteractableFound.Broadcast(Best);
		}
	}

#if !UE_BUILD_SHIPPING
	if (bDraw)
	{
		InteractionDebug::DrawPass(GetWorld(), GetSightOrigin(), DebugPoints, Best, DetectionTickRate);
	}
#endif
}

void UInteractionComponent::SetBestTarget(UInteractableComponent* Target)
{
	UInteractableComponent* PreviousTarget = CurrentBestTarget.Get();
	const bool bPreviousDestroyed = bHasTarget && !PreviousTarget;
	if (UInteractableComponent* Hooked = HookedTargetInteractable.Get())
	{
		Hooked->OnOptionsChanged.RemoveDynamic(this, &UInteractionComponent::HandleTargetOptionsChanged);
	}
	HookedTargetInteractable.Reset();

	if (bPreviousDestroyed || (PreviousTarget && PreviousTarget != Target))
	{
		// Null when the point is gone: there is nothing left to name, and the prompt still has to go.
		OnInteractableLost.Broadcast(PreviousTarget);
	}

	CurrentBestTarget = Target;
	bHasTarget = Target != nullptr;
	AnnouncedOffer = DescribeOffer(Target);

	if (Target)
	{
		// Prompt text can depend on the target's state (a lit vs. dark torch): follow it while it is the target.
		Target->OnOptionsChanged.AddUniqueDynamic(this, &UInteractionComponent::HandleTargetOptionsChanged);
		HookedTargetInteractable = Target;
		if (Target != PreviousTarget)
		{
			OnInteractableFound.Broadcast(Target);
		}
	}
}

void UInteractionComponent::HandleTargetOptionsChanged(UInteractableComponent* Interactable)
{
	UInteractableComponent* Target = CurrentBestTarget.Get();
	if (Target && Interactable == Target)
	{
		AnnouncedOffer = DescribeOffer(Target);
		OnInteractableFound.Broadcast(Target);
	}
}

FString UInteractionComponent::DescribeOffer(const UInteractableComponent* Point) const
{
	if (!Point)
	{
		return FString();
	}
	AActor* Owner = GetOwner();
	FString Offer = Point->GetStatusTextFor(Owner).ToString();
	for (const bool bAlternate : { false, true })
	{
		FInteractionOption Option;
		Offer += TEXT('\n');
		if (Point->GetOptionForKey(Owner, bAlternate, Option))
		{
			Offer += FString::Printf(TEXT("%s|%s|%.3f|%d"), *Option.InteractionType.ToString(), *Option.DisplayText.ToString(),
				Option.bRequiresHold ? Option.HoldDuration : 0.0f, Option.bRepeatWhileHeld ? 1 : 0);
		}
	}
	return Offer;
}

void UInteractionComponent::RefreshCurrentTarget()
{
	if (UInteractableComponent* Target = CurrentBestTarget.Get())
	{
		OnInteractableFound.Broadcast(Target);
	}
}

AActor* UInteractionComponent::GetCurrentTargetActor() const
{
	const UInteractableComponent* Target = CurrentBestTarget.Get();
	return Target ? Target->GetOwner() : nullptr;
}

// ===========================================================================
// Targeting
// ===========================================================================

void UInteractionComponent::GetTargetingView(FVector& OutLocation, FVector& OutDirection) const
{
	const AActor* Owner = GetOwner();
	OutLocation = Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
	OutDirection = Owner ? Owner->GetActorForwardVector() : FVector::ForwardVector;

	const APawn* Pawn = Cast<APawn>(Owner);
	const APlayerController* PC = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
	if (PC && PC->PlayerCameraManager)
	{
		OutLocation = PC->PlayerCameraManager->GetCameraLocation();
		OutDirection = PC->PlayerCameraManager->GetCameraRotation().Vector();
	}
}

float UInteractionComponent::ScoreCandidate_Implementation(UInteractableComponent* Point) const
{
	if (!Point)
	{
		return -FLT_MAX;
	}
	FVector ViewLocation;
	FVector ViewDirection;
	GetTargetingView(ViewLocation, ViewDirection);
	const float Angle = InteractionTargeting::AngleTo(ViewLocation, ViewDirection, Point->GetInteractionLocation());
	return InteractionTargeting::DefaultScore(Angle, Point->InteractionPriority, Targeting);
}

bool UInteractionComponent::CanSeePoint(const UInteractableComponent* Point) const
{
	return TraceSight(Point, nullptr);
}

FVector UInteractionComponent::GetSightOrigin() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return FVector::ZeroVector;
	}
	const APawn* Pawn = Cast<APawn>(Owner);
	return Pawn ? Pawn->GetPawnViewLocation() : Owner->GetActorLocation();
}

bool UInteractionComponent::TraceSight(const UInteractableComponent* Point, FVector* OutBlockedAt) const
{
	const AActor* Owner = GetOwner();
	const AActor* PointOwner = Point ? Point->GetOwner() : nullptr;
	const UWorld* World = GetWorld();
	if (!Owner || !PointOwner || !World)
	{
		return false;
	}

	const FVector Eyes = GetSightOrigin();
	const FVector Place = Point->GetInteractionLocation();
	if (OutBlockedAt)
	{
		*OutBlockedAt = Eyes;
	}

	// The interactor, what it carries and the point's own actor never hide the point.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(InteractionSight), false, Owner);
	TArray<AActor*> Attached;
	Owner->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	Params.AddIgnoredActor(PointOwner);

	// People and other interactables are not the world: the trace goes on past them, a bounded number of times.
	constexpr int32 MaxSkipped = 8;
	for (int32 Skipped = 0; Skipped <= MaxSkipped; ++Skipped)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Eyes, Place, ECC_Visibility, Params))
		{
			return true;
		}
		const AActor* HitActor = Hit.GetActor();
		if (HitActor && (HitActor->IsA<APawn>() || HitActor->FindComponentByClass<UInteractableComponent>()))
		{
			Params.AddIgnoredActor(HitActor);
			continue;
		}

		// The world. A point's body may belong to another actor (a container's mesh, the wall a torch hangs on): a hit
		// that close to the point's owner is the thing itself, not something in the way.
		if (OutBlockedAt)
		{
			*OutBlockedAt = Hit.ImpactPoint;
		}
		const double Slack = Targeting.SightSlack;
		FBox Bounds(ForceInit);
		if (Point->GetOwnerCollidingBounds(Bounds))
		{
			return Bounds.ExpandBy(Slack).IsInsideOrOn(Hit.ImpactPoint);
		}
		return FVector::DistSquared(Hit.ImpactPoint, Place) <= FMath::Square(Slack);
	}
	return false;
}

UInteractableComponent* UInteractionComponent::FindPointOn(AActor* TargetActor) const
{
	if (!IsValid(TargetActor) || !GetOwner())
	{
		return nullptr;
	}
	FVector ViewLocation;
	FVector ViewDirection;
	GetTargetingView(ViewLocation, ViewDirection);
	const FVector OwnerLocation = GetOwner()->GetActorLocation();

	UInteractableComponent* Best = nullptr;
	bool bBestUsable = false;
	float BestAngle = 0.0f;
	double BestDistance = 0.0;
	TInlineComponentArray<UInteractableComponent*> Points;
	TargetActor->GetComponents(Points);
	for (UInteractableComponent* Point : Points)
	{
		if (!Point->IsEnabled())
		{
			continue;
		}
		// A point the request check allows comes before one it refuses: on an actor with several points (a vehicle's
		// doors) the request must not go to a point that is out of range or refuses this interactor while another
		// would answer.
		const bool bUsable = CheckInteraction(Point, FGameplayTag()) == EInteractionResult::Success;
		const FVector Place = Point->GetInteractionLocation();
		const float Angle = InteractionTargeting::AngleTo(ViewLocation, ViewDirection, Place);
		const double Distance = FVector::Dist(OwnerLocation, Place);
		// A usable point first; then the smallest angle; of equal angles the nearer; of equal distances the name that
		// sorts first.
		bool bBetter = !Best;
		if (Best && bUsable != bBestUsable)
		{
			bBetter = bUsable;
		}
		else if (Best)
		{
			bBetter = Angle < BestAngle
				|| (Angle == BestAngle && (Distance < BestDistance
					|| (Distance == BestDistance && Point->GetPathName() < Best->GetPathName())));
		}
		if (bBetter)
		{
			Best = Point;
			bBestUsable = bUsable;
			BestAngle = Angle;
			BestDistance = Distance;
		}
	}
	return Best;
}

// ===========================================================================
// Instant Interaction
// ===========================================================================

EInteractionResult UInteractionComponent::TryInteract(FGameplayTag InteractionType)
{
	return TryInteractWithPoint(CurrentBestTarget.Get(), InteractionType);
}

EInteractionResult UInteractionComponent::TryInteractWith(AActor* TargetActor, FGameplayTag InteractionType)
{
	return TryInteractWithPoint(FindPointOn(TargetActor), InteractionType);
}

bool UInteractionComponent::GetOfferedOption(const UInteractableComponent* Point, bool bAlternate, FInteractionOption& OutOption) const
{
	return Point && Point->GetOptionForKey(GetOwner(), bAlternate, OutOption);
}

bool UInteractionComponent::IsHold(const FInteractionOption& Option)
{
	return Option.bRequiresHold && Option.HoldDuration > 0.0f;
}

EInteractionResult UInteractionComponent::PressInteract(bool bAlternate)
{
	UInteractableComponent* Point = CurrentBestTarget.Get();
	FInteractionOption Option;
	if (!GetOfferedOption(Point, bAlternate, Option))
	{
		return EInteractionResult::Failed;
	}
	if (!IsHold(Option))
	{
		return TryInteractWithPoint(Point, Option.InteractionType);
	}

	const EInteractionResult Result = StartChanneledInteraction(Point, Option.InteractionType, Option.HoldDuration);
	if (Result == EInteractionResult::InProgress)
	{
		KeyHold.bActive = true;
		KeyHold.bAlternate = bAlternate;
		KeyHold.Point = Point;
		KeyHold.InteractionType = Option.InteractionType;
	}
	return Result;
}

void UInteractionComponent::ReleaseInteract(bool bAlternate)
{
	if (!KeyHold.bActive || KeyHold.bAlternate != bAlternate)
	{
		return;
	}
	KeyHold.bActive = false;

	const bool bItsChannel = ChanneledState == EChanneledState::Channeling && ChanneledTarget.Get() == KeyHold.Point.Get()
		&& ChanneledInteractionType == KeyHold.InteractionType;
	if (!bItsChannel)
	{
		return;
	}
	// A client whose hold has run its time waits for the server, which has completed it or is about to: a cancel now
	// would report a hold cancelled that the server then completes.
	if (!GetOwner()->HasAuthority() && ChanneledElapsed >= ChanneledDuration)
	{
		return;
	}
	CancelChanneledInteraction();
}

void UInteractionComponent::ContinueKeyHold(UInteractableComponent* Point, FGameplayTag InteractionType, EInteractionResult Result)
{
	if (!KeyHold.bActive)
	{
		return;
	}
	FInteractionOption Option;
	const bool bRepeats = Result == EInteractionResult::Success && Point && KeyHold.Point.Get() == Point
		&& KeyHold.InteractionType == InteractionType
		// The player has looked away to another point: the key went down on this one.
		&& CurrentBestTarget.Get() == Point
		&& Point->ResolveOption(GetOwner(), InteractionType, Option)
		&& Option.bRequiresHold && Option.bRepeatWhileHeld && Option.bAlternateKey == KeyHold.bAlternate;
	if (!bRepeats || StartChanneledInteraction(Point, InteractionType, Option.HoldDuration) != EInteractionResult::InProgress)
	{
		KeyHold.bActive = false;
	}
}

EInteractionResult UInteractionComponent::TryInteractWithPoint(UInteractableComponent* Point, FGameplayTag InteractionType)
{
	if (CheckInteraction(Point, InteractionType) != EInteractionResult::Success)
	{
		return EInteractionResult::Failed;
	}

	// What the point does not offer this interactor is refused here, before anything goes to the server (which would
	// refuse it the same way).
	FInteractionOption Offered;
	if (!Point->ResolveOption(GetOwner(), InteractionType, Offered))
	{
		return EInteractionResult::Failed;
	}
	// A hold is held: PressInteract or StartChanneledInteraction runs it, and the server times it.
	if (IsHold(Offered))
	{
		return EInteractionResult::Failed;
	}

	// Client: route through server
	if (!GetOwner()->HasAuthority())
	{
		ServerRPC_RequestInteract(Point, InteractionType);
		return EInteractionResult::InProgress;
	}

	// Server/standalone: execute directly
	FInteractionContext Context = MakeContext(Point, InteractionType);
	OnInteractionStarted.Broadcast(Context);

	EInteractionResult Result = Point->Interact(GetOwner(), InteractionType);

	if (Result == EInteractionResult::Success)
	{
		OnInteractionCompleted.Broadcast(Context, Result);
	}
	else
	{
		OnInteractionFailed.Broadcast(Context, Result);
	}

	return Result;
}

// ===========================================================================
// Channeled Interaction
// ===========================================================================

EInteractionResult UInteractionComponent::StartChanneledInteraction(UInteractableComponent* Point, FGameplayTag InteractionType, float Duration)
{
	if (ChanneledState == EChanneledState::Channeling)
	{
		return EInteractionResult::Failed; // Already channeling
	}

	const EInteractionResult Check = CheckInteraction(Point, InteractionType);
	if (Check != EInteractionResult::Success)
	{
		return Check;
	}

	const float ChannelDuration = ResolveChannelDuration(Point, InteractionType, Duration);
	if (ChannelDuration <= 0.0f)
	{
		return EInteractionResult::Failed;
	}

	if (!GetOwner()->HasAuthority())
	{
		// The server checks again and runs the authoritative channel; this copy only shows progress.
		ServerRPC_StartChanneledInteraction(Point, InteractionType, Duration);
	}

	BeginChannel(Point, InteractionType, ChannelDuration);

	FInteractionContext Context = MakeContext(Point, InteractionType);
	OnInteractionStarted.Broadcast(Context);
	return EInteractionResult::InProgress;
}

void UInteractionComponent::CancelChanneledInteraction()
{
	if (ChanneledState != EChanneledState::Channeling)
	{
		return;
	}

	if (!GetOwner()->HasAuthority())
	{
		ServerRPC_CancelChanneledInteraction();
	}

	ChanneledState = EChanneledState::Cancelled;
	// One channel runs at a time: a key's hold that is cancelled, by the key or by a cancel rule, does not start again.
	KeyHold.bActive = false;

	UInteractableComponent* Point = ChanneledTarget.Get();
	FInteractionContext Context = MakeContext(Point, ChanneledInteractionType);
	OnInteractionFailed.Broadcast(Context, EInteractionResult::Cancelled);

	// The server ended a remote player's channel (moved away, target gone): its client stops showing progress. The
	// point is null when it is gone; the client ends its channel on an answer that names none.
	if (GetOwner()->HasAuthority() && IsRemotelyControlled())
	{
		ClientRPC_InteractionResult(Point, ChanneledInteractionType, EInteractionResult::Cancelled);
	}

	EndChannel();
}

void UInteractionComponent::TickChanneling(float DeltaTime)
{
	// Check cancel conditions
	const UInteractableComponent* Point = ChanneledTarget.Get();
	if (!Point || !Point->IsEnabled())
	{
		CancelChanneledInteraction();
		return;
	}

	// Movement threshold check
	float MoveDist = FVector::Dist(GetOwner()->GetActorLocation(), ChanneledStartLocation);
	if (MoveDist > CancelMoveThreshold)
	{
		CancelChanneledInteraction();
		return;
	}

	// Range check, to the point's place: the point may ride a part of its owner that moves
	float Dist = FVector::Dist(GetOwner()->GetActorLocation(), Point->GetInteractionLocation());
	if (Dist > InteractionRange * 1.1f)
	{
		CancelChanneledInteraction();
		return;
	}

	const bool bWasFull = ChanneledElapsed >= ChanneledDuration;
	ChanneledElapsed += DeltaTime;
	ChanneledProgress = FMath::Clamp(ChanneledElapsed / ChanneledDuration, 0.0f, 1.0f);
	if (!bWasFull)
	{
		OnChanneledProgress.Broadcast(ChanneledProgress);
	}

	if (ChanneledElapsed < ChanneledDuration)
	{
		return;
	}

	if (GetOwner()->HasAuthority())
	{
		CompleteChanneledInteraction();
	}
	else if (ChanneledElapsed >= ChanneledDuration + ChannelResultTimeout)
	{
		// A client never completes: it holds at full progress for the server's result (G92). None came.
		UE_LOG(LogIAP, Warning, TEXT("Channeled interaction with %s of %s: no result from the server after %.1f s; cancelled."),
			*Point->GetName(), *GetNameSafe(Point->GetOwner()), ChannelResultTimeout);
		CancelChanneledInteraction();
	}
}

void UInteractionComponent::CompleteChanneledInteraction()
{
	// Interact runs on the authority only: a client's channel is a progress display (G92).
	if (!GetOwner()->HasAuthority())
	{
		return;
	}

	UInteractableComponent* Point = ChanneledTarget.Get();
	const FGameplayTag InteractionType = ChanneledInteractionType;

	ChanneledState = EChanneledState::Completed;

	FInteractionContext Context = MakeContext(Point, InteractionType);

	EInteractionResult Result = EInteractionResult::Failed;
	if (Point)
	{
		Result = Point->Interact(GetOwner(), InteractionType);
		if (Result == EInteractionResult::Success)
		{
			OnInteractionCompleted.Broadcast(Context, Result);
		}
		else
		{
			OnInteractionFailed.Broadcast(Context, Result);
		}
	}

	if (IsRemotelyControlled())
	{
		ClientRPC_InteractionResult(Point, InteractionType, Result);
	}

	EndChannel();
	// A host's or a standalone player's key is still down on a hold that repeats: the next one starts here.
	ContinueKeyHold(Point, InteractionType, Result);
}

float UInteractionComponent::ResolveChannelDuration(const UInteractableComponent* Point, FGameplayTag InteractionType, float Duration) const
{
	if (!Point)
	{
		return 0.0f;
	}

	// The option as this interactor sees it (an options modifier may change or withhold it); no type means the first
	// key's, as Interact does.
	FInteractionOption Option;
	if (!Point->ResolveOption(GetOwner(), InteractionType, Option))
	{
		return 0.0f;
	}

	const float HoldFloor = Option.bRequiresHold ? Option.HoldDuration : 0.0f;
	return FMath::Max(Duration, HoldFloor);
}

bool UInteractionComponent::IsRemotelyControlled() const
{
	if (const APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		return Pawn->GetController() && !Pawn->IsLocallyControlled();
	}
	if (const AController* Controller = Cast<AController>(GetOwner()))
	{
		return !Controller->IsLocalController();
	}
	return false;
}

void UInteractionComponent::BeginChannel(UInteractableComponent* Point, FGameplayTag InteractionType, float Duration)
{
	ChanneledTarget = Point;
	ChanneledInteractionType = InteractionType;
	ChanneledDuration = Duration;
	ChanneledElapsed = 0.0f;
	ChanneledProgress = 0.0f;
	ChanneledStartLocation = GetOwner()->GetActorLocation();
	ChanneledState = EChanneledState::Channeling;
	// Detection enables the tick on the locally controlled pawn only; a server channel for a remote player needs it too.
	PrimaryComponentTick.SetTickFunctionEnable(true);
}

void UInteractionComponent::EndChannel()
{
	ChanneledState = EChanneledState::Idle;
	ChanneledTarget = nullptr;
	ChanneledElapsed = 0.0f;
	ChanneledProgress = 0.0f;
	// The tick stays on while detection runs (UpdateDetectionActive); otherwise it was on for this channel only.
	const UWorld* World = GetWorld();
	if (!World || !World->GetTimerManager().IsTimerActive(DetectionTimerHandle))
	{
		PrimaryComponentTick.SetTickFunctionEnable(false);
	}
}

// ===========================================================================
// Server RPCs
// ===========================================================================

void UInteractionComponent::ServerRPC_RequestInteract_Implementation(UInteractableComponent* Point,
	FGameplayTag InteractionType)
{
	// 1. The client's checks again, with 10% range tolerance for latency. A point that did not resolve here is null: Failed.
	const EInteractionResult Check = CheckInteraction(Point, InteractionType, 1.1f);
	if (Check != EInteractionResult::Success)
	{
		ClientRPC_InteractionResult(Point, InteractionType, Check);
		return;
	}

	// 2. An option that takes a hold does not run at once: only the channel this server times completes it. No honest
	// client sends this (its own request refuses the same option), so it is logged.
	FInteractionOption Offered;
	if (Point->ResolveOption(GetOwner(), InteractionType, Offered) && IsHold(Offered))
	{
		UE_LOG(LogIAP, Warning, TEXT("%s asked to run %s on %s at once: the option takes a hold of %.2f s. Refused."),
			*GetNameSafe(GetOwner()), *InteractionType.ToString(), *GetNameSafe(Point->GetOwner()), Offered.HoldDuration);
		ClientRPC_InteractionResult(Point, InteractionType, EInteractionResult::Failed);
		return;
	}

	// 3. Execute
	EInteractionResult Result = Point->Interact(GetOwner(), InteractionType);

	// 4. Notify client
	ClientRPC_InteractionResult(Point, InteractionType, Result);
}

void UInteractionComponent::ServerRPC_StartChanneledInteraction_Implementation(UInteractableComponent* Point,
	FGameplayTag InteractionType, float Duration)
{
	// A refusal answers, so the client stops the progress it already shows.
	if (ChanneledState == EChanneledState::Channeling)
	{
		ClientRPC_InteractionResult(Point, InteractionType, EInteractionResult::Failed);
		return;
	}

	// The same checks as the instant path, CanInteract included (G92)
	const EInteractionResult Check = CheckInteraction(Point, InteractionType, 1.1f);
	if (Check != EInteractionResult::Success)
	{
		ClientRPC_InteractionResult(Point, InteractionType, Check);
		return;
	}

	// The option must be offered, and its hold is the server's length, whatever the client asked
	const float ChannelDuration = ResolveChannelDuration(Point, InteractionType, Duration);
	if (ChannelDuration <= 0.0f)
	{
		ClientRPC_InteractionResult(Point, InteractionType, EInteractionResult::Failed);
		return;
	}

	// Server starts its own channeling state machine; it alone completes it
	BeginChannel(Point, InteractionType, ChannelDuration);
}

void UInteractionComponent::ServerRPC_CancelChanneledInteraction_Implementation()
{
	// The client cancelled and already reported it; no answer.
	if (ChanneledState == EChanneledState::Channeling)
	{
		EndChannel();
	}
}

// ===========================================================================
// Client RPC
// ===========================================================================

void UInteractionComponent::ClientRPC_InteractionResult_Implementation(UInteractableComponent* Point,
	FGameplayTag InteractionType, EInteractionResult Result)
{
	// The server's word ends this client's copy of a channel with that point (completed, refused or cancelled there).
	// An answer that names no point is about a point that is gone or never resolved on the server: one channel runs at a
	// time, so it is this one's.
	const bool bEndsChannel = ChanneledState == EChanneledState::Channeling && (!Point || ChanneledTarget.Get() == Point);
	if (bEndsChannel)
	{
		EndChannel();
	}
	else if (Result == EInteractionResult::Cancelled)
	{
		// The client ended this channel itself and has reported it.
		return;
	}

	FInteractionContext Context = MakeContext(Point, InteractionType);

	if (Result == EInteractionResult::Success)
	{
		OnInteractionCompleted.Broadcast(Context, Result);
	}
	else
	{
		OnInteractionFailed.Broadcast(Context, Result);
	}

	// This client's key is still down on a hold that repeats: the next one starts, and asks the server again.
	if (bEndsChannel)
	{
		ContinueKeyHold(Point, InteractionType, Result);
	}
}

// ===========================================================================
// Validation Helpers
// ===========================================================================

EInteractionResult UInteractionComponent::CheckInteraction(const UInteractableComponent* Point, FGameplayTag InteractionType,
	float RangeTolerance) const
{
	// 1. The point resolves
	if (!IsValid(Point) || !IsValid(Point->GetOwner()) || !GetOwner())
	{
		return EInteractionResult::Failed;
	}

	// 2. Its place is within range of the owner
	const double Distance = FVector::Dist(GetOwner()->GetActorLocation(), Point->GetInteractionLocation());
	if (Distance > InteractionRange * RangeTolerance)
	{
		return EInteractionResult::OutOfRange;
	}

	// 3. It is enabled
	if (!Point->IsEnabled())
	{
		return EInteractionResult::Failed;
	}

	// 4. It allows this interactor
	if (!Point->CanInteract(GetOwner(), MakeContext(Point, InteractionType)))
	{
		return EInteractionResult::NotAllowed;
	}

	// 5. The owner does not refuse for itself (a seated character interacts with nothing)
	if (GetOwner()->Implements<UCGFInteractionSourceInterface>() && ICGFInteractionSourceInterface::Execute_IsInteractionRefused(GetOwner()))
	{
		return EInteractionResult::NotAllowed;
	}

	return EInteractionResult::Success;
}

FInteractionContext UInteractionComponent::MakeContext(const UInteractableComponent* Point, FGameplayTag InteractionType) const
{
	FInteractionContext Context;
	Context.Interactor = GetOwner();
	Context.InteractionType = InteractionType;
	if (Point && GetOwner())
	{
		Context.InteractableActor = Point->GetOwner();
		Context.InteractionLocation = Point->GetInteractionLocation();
		Context.Distance = static_cast<float>(FVector::Dist(GetOwner()->GetActorLocation(), Context.InteractionLocation));
	}
	return Context;
}
