#pragma once

#include "CoreMinimal.h"

class UInteractableComponent;
class UWorld;

#if !UE_BUILD_SHIPPING

/**
 * The interaction system's debug drawing (the console variable Interaction.Debug.Draw): what a detection pass of the
 * local player saw, drawn in the world for the length of the pass. Not in Shipping builds.
 */
namespace InteractionDebug
{
	/** One interaction point of an actor the pass's detection strategy found. */
	struct FPointRecord
	{
		/** The point. */
		const UInteractableComponent* Point = nullptr;

		/** The point's place. */
		FVector Place = FVector::ZeroVector;

		/** Degrees between the view's direction and the line from the view to the point. */
		float AngleDegrees = 0.0f;

		/** From the interactor's owner to the point. */
		float Distance = 0.0f;

		/** The point is enabled, allows the interactor and is within range (so its sight was traced). */
		bool bWithinRange = false;

		/** Nothing hid the point (meaningful when bWithinRange). */
		bool bSeen = false;

		/** Where the sight trace was blocked (meaningful when bWithinRange and not bSeen). */
		FVector BlockedAt = FVector::ZeroVector;
	};

	/** @return True when Interaction.Debug.Draw is 1 */
	bool IsDrawing();

	/**
	 * Draw a pass: a sphere at every point (green the target, yellow in reach, red out of reach or unseen), the sight line
	 * to each point whose sight was traced (red to the hit where it was blocked, with a dot at the hit), and a line of
	 * text at each point (its owner and name, its angle, its distance).
	 * @param World   The world to draw in
	 * @param Eyes    Where the sight traces started
	 * @param Points  The pass's points
	 * @param Target  The pass's target, or null
	 * @param Seconds How long the drawing stays (the time to the next pass)
	 */
	void DrawPass(const UWorld* World, const FVector& Eyes, TConstArrayView<FPointRecord> Points, const UInteractableComponent* Target, float Seconds);
}

#endif // !UE_BUILD_SHIPPING
