#pragma once

#include "CoreMinimal.h"
#include "InteractionTargeting.generated.h"

class UInteractableComponent;

/**
 * The numbers of the aim-first choice among interaction points (D296): range says what is in reach, and among the points
 * in reach the one nearest the centre of the view is the target. Held by UInteractionComponent, changeable in play.
 */
USTRUCT(BlueprintType)
struct INTERACTIONPLUGIN_API FInteractionTargetingSettings
{
	GENERATED_BODY()

	/** A point within this angle of the view's direction can be chosen by aim. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Targeting", meta = (ClampMin = "0", ClampMax = "90"))
	float AimConeDegrees = 25.0f;

	/** With nothing in the cone, the nearest point within this distance of the interactor is the target: arm's reach. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Targeting", meta = (ClampMin = "0"))
	float CloseReach = 150.0f;

	/** A point in the cone takes the target from the current one only when its score is better by more than this. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Targeting", meta = (ClampMin = "0"))
	float StickDegrees = 4.0f;

	/** By nearness, a point takes the target from the current one only when it is nearer by more than this. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Targeting", meta = (ClampMin = "0"))
	float StickDistance = 25.0f;

	/** Each step of a point's InteractionPriority counts as this many degrees nearer the view's centre, inside the cone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Targeting", meta = (ClampMin = "0"))
	float PriorityDegrees = 2.0f;

	/** A blocking hit this close to the point's owner's colliding bounds (to the point, for an owner with none) does not hide the point. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Targeting", meta = (ClampMin = "0"))
	float SightSlack = 20.0f;
};

/** One point in reach, as the choice sees it. */
struct FInteractionCandidate
{
	/** The point; an identity to the choice, never dereferenced by it. */
	UInteractableComponent* Point = nullptr;

	/** Degrees between the view's direction and the line from the view to the point. */
	float AngleDegrees = 180.0f;

	/** From the interactor's owner to the point. */
	float Distance = 0.0f;

	/** Higher is better; orders the points inside the cone. */
	float Score = 0.0f;

	/** The point's path name: the last tie-break, so equal candidates resolve the same way on every pass. */
	FString SortKey;
};

namespace InteractionTargeting
{
	/**
	 * The angle a point is off the view's centre.
	 * @param ViewLocation  Where the view is
	 * @param ViewDirection The way it looks (need not be normalized)
	 * @param Point         The point's place
	 * @return Degrees, 0 to 180; 180 when the point is at the view's location or the view has no direction
	 */
	INTERACTIONPLUGIN_API float AngleTo(const FVector& ViewLocation, const FVector& ViewDirection, const FVector& Point);

	/**
	 * The default score of a point inside the cone.
	 * @param AngleDegrees The point's angle off the view's centre
	 * @param Priority     The point's InteractionPriority
	 * @param Settings     The targeting numbers
	 * @return The angle with PriorityDegrees taken off for each step of priority, negated (higher is better)
	 */
	INTERACTIONPLUGIN_API float DefaultScore(float AngleDegrees, int32 Priority, const FInteractionTargetingSettings& Settings);

	/**
	 * Choose the target among the points in reach. The points inside the cone are chosen from by score; when there are
	 * none, the points within the close reach by nearness. The current target is kept in whichever of the two is chosen
	 * from, unless another beats it by the stick margin. Ties go to the nearer point, then to the smaller sort key.
	 * @param InReach  The points in reach (enabled, allowed, within range, seen)
	 * @param Current  The current target, or null
	 * @param Settings The targeting numbers
	 * @return The index into InReach of the target, or INDEX_NONE
	 */
	INTERACTIONPLUGIN_API int32 Choose(TConstArrayView<FInteractionCandidate> InReach, const UInteractableComponent* Current,
		const FInteractionTargetingSettings& Settings);
}
