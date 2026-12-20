#include "Types/InteractionTargeting.h"

float InteractionTargeting::AngleTo(const FVector& ViewLocation, const FVector& ViewDirection, const FVector& Point)
{
	const FVector ToPoint = (Point - ViewLocation).GetSafeNormal();
	const FVector Direction = ViewDirection.GetSafeNormal();
	if (ToPoint.IsZero() || Direction.IsZero())
	{
		// No line to measure against: as far off the view's centre as a point can be, so aim never chooses it.
		return 180.0f;
	}
	return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Direction, ToPoint)), -1.0f, 1.0f)));
}

float InteractionTargeting::DefaultScore(float AngleDegrees, int32 Priority, const FInteractionTargetingSettings& Settings)
{
	return -(AngleDegrees - static_cast<float>(Priority) * Settings.PriorityDegrees);
}

int32 InteractionTargeting::Choose(TConstArrayView<FInteractionCandidate> InReach, const UInteractableComponent* Current,
	const FInteractionTargetingSettings& Settings)
{
	// The current target's index in a tier, and the tier's best by Better (a strict order, so equal candidates resolve
	// the same way whatever their order in the array).
	auto Pick = [&InReach, Current](TFunctionRef<bool(const FInteractionCandidate&)> InTier,
		TFunctionRef<bool(const FInteractionCandidate&, const FInteractionCandidate&)> Better, int32& OutBest, int32& OutCurrent)
	{
		OutBest = INDEX_NONE;
		OutCurrent = INDEX_NONE;
		for (int32 Index = 0; Index < InReach.Num(); ++Index)
		{
			const FInteractionCandidate& Candidate = InReach[Index];
			if (!Candidate.Point || !InTier(Candidate))
			{
				continue;
			}
			if (Current && Candidate.Point == Current)
			{
				OutCurrent = Index;
			}
			if (OutBest == INDEX_NONE || Better(Candidate, InReach[OutBest]))
			{
				OutBest = Index;
			}
		}
	};

	int32 Best = INDEX_NONE;
	int32 Held = INDEX_NONE;

	// By aim: the points inside the cone, by score.
	Pick([&Settings](const FInteractionCandidate& Candidate) { return Candidate.AngleDegrees <= Settings.AimConeDegrees; },
		[](const FInteractionCandidate& A, const FInteractionCandidate& B)
		{
			if (A.Score != B.Score)
			{
				return A.Score > B.Score;
			}
			if (A.Distance != B.Distance)
			{
				return A.Distance < B.Distance;
			}
			return A.SortKey < B.SortKey;
		}, Best, Held);
	if (Best != INDEX_NONE)
	{
		return (Held != INDEX_NONE && InReach[Best].Score <= InReach[Held].Score + Settings.StickDegrees) ? Held : Best;
	}

	// Nothing is aimed at: the points within arm's reach, by nearness.
	Pick([&Settings](const FInteractionCandidate& Candidate) { return Candidate.Distance <= Settings.CloseReach; },
		[](const FInteractionCandidate& A, const FInteractionCandidate& B)
		{
			if (A.Distance != B.Distance)
			{
				return A.Distance < B.Distance;
			}
			return A.SortKey < B.SortKey;
		}, Best, Held);
	if (Best != INDEX_NONE)
	{
		return (Held != INDEX_NONE && InReach[Best].Distance >= InReach[Held].Distance - Settings.StickDistance) ? Held : Best;
	}
	return INDEX_NONE;
}
