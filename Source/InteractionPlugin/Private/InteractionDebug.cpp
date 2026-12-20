#include "InteractionDebug.h"

#if !UE_BUILD_SHIPPING

#include "Components/InteractableComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"

namespace InteractionDebug
{
	static TAutoConsoleVariable<int32> CVarDraw(
		TEXT("Interaction.Debug.Draw"),
		0,
		TEXT("Draw what the local player's interaction detection sees, each pass: a sphere at every interaction point of the ")
		TEXT("detected actors (green the target, yellow in reach, red out of reach or unseen), the sight line to each (red where ")
		TEXT("it was blocked, with a dot at the hit), and each point's owner, name, angle from the view and distance. 0 off, 1 on."),
		ECVF_Cheat);

	bool IsDrawing()
	{
		return CVarDraw.GetValueOnGameThread() != 0;
	}

	void DrawPass(const UWorld* World, const FVector& Eyes, TConstArrayView<FPointRecord> Points, const UInteractableComponent* Target, float Seconds)
	{
		if (!World)
		{
			return;
		}
		for (const FPointRecord& Record : Points)
		{
			const bool bInReach = Record.bWithinRange && Record.bSeen;
			const FColor Color = (Record.Point && Record.Point == Target) ? FColor::Green : (bInReach ? FColor::Yellow : FColor::Red);
			DrawDebugSphere(World, Record.Place, 8.0f, 8, Color, false, Seconds, 0, 1.0f);

			if (Record.bWithinRange)
			{
				if (Record.bSeen)
				{
					DrawDebugLine(World, Eyes, Record.Place, Color, false, Seconds, 0, 0.5f);
				}
				else
				{
					DrawDebugLine(World, Eyes, Record.BlockedAt, FColor::Red, false, Seconds, 0, 1.0f);
					DrawDebugPoint(World, Record.BlockedAt, 10.0f, FColor::Red, false, Seconds);
				}
			}

			const FString Text = FString::Printf(TEXT("%s.%s  %.0f deg  %.0f uu%s"),
				*GetNameSafe(Record.Point ? Record.Point->GetOwner() : nullptr), *GetNameSafe(Record.Point), Record.AngleDegrees, Record.Distance,
				Record.bWithinRange ? (Record.bSeen ? TEXT("") : TEXT("  unseen")) : TEXT("  out of reach"));
			DrawDebugString(World, Record.Place + FVector(0.0, 0.0, 14.0), Text, nullptr, Color, Seconds, true);
		}
	}
}

#endif // !UE_BUILD_SHIPPING
