#include "Misc/AutomationTest.h"
#include "Components/InteractableComponent.h"
#include "InteractionTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

// ---------------------------------------------------------------------------
// An interaction point's place (the vehicle plan's P3a, D296): with nothing set it is the centre of the owner's colliding
// bounds (the origin for an owner with no colliding component), with a component it rides that component (and its
// socket) with an offset in its space, and with an offset alone it is that offset in the actor's space. It is read live.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPointsPlaceTest,
	"Interaction.Points.Place",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPointsPlaceTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionPointsPlaceTest"));
	UWorld* World = Scope.World;
	const double Tolerance = 0.1;
	auto TestPlace = [this, Tolerance](const TCHAR* What, const FVector& Got, const FVector& Want)
	{
		if (!Got.Equals(Want, Tolerance))
		{
			AddError(FString::Printf(TEXT("%s: the place is %s, not %s"), What, *Got.ToString(), *Want.ToString()));
		}
	};

	// Nothing set, a colliding cube 200 uu above the origin: the bounds' centre, not the origin.
	AActor* Boxed = nullptr;
	UInteractableComponent* BoxedPoint = SpawnWith<UInteractableComponent>(World, FVector(1000.0, 0.0, 0.0), false, Boxed);
	if (!TestNotNull(TEXT("The engine's cube mesh"), AddBlockingCube(Boxed, FVector(0.0, 0.0, 200.0))))
	{
		return true;
	}
	TestPlace(TEXT("Nothing set, a colliding cube"), BoxedPoint->GetInteractionLocation(), FVector(1000.0, 0.0, 200.0));
	FBox Bounds(ForceInit);
	TestTrue(TEXT("An owner with a colliding component has colliding bounds"), BoxedPoint->GetOwnerCollidingBounds(Bounds));
	TestTrue(TEXT("The bounds are the cube's"), Bounds.GetCenter().Equals(FVector(1000.0, 0.0, 200.0), Tolerance) && Bounds.GetExtent().Equals(FVector(50.0), Tolerance));

	// Nothing set, no colliding component: the origin.
	AActor* Bare = nullptr;
	UInteractableComponent* BarePoint = SpawnWith<UInteractableComponent>(World, FVector(0.0, 500.0, 0.0), false, Bare);
	TestPlace(TEXT("Nothing set, no colliding component"), BarePoint->GetInteractionLocation(), FVector(0.0, 500.0, 0.0));
	TestFalse(TEXT("An owner with no colliding component has no colliding bounds"), BarePoint->GetOwnerCollidingBounds(Bounds));

	// A component and an offset in its space, on an actor turned 90 degrees of yaw.
	AActor* Turned = nullptr;
	UInteractableComponent* TurnedPoint = SpawnWith<UInteractableComponent>(World, FVector::ZeroVector, false, Turned, FRotator(0.0, 90.0, 0.0));
	USceneComponent* Marker = AddMarker(Turned, FVector(50.0, 0.0, 0.0));
	TurnedPoint->SetPoint(Marker, NAME_None, FVector(10.0, 0.0, 0.0));
	TestPlace(TEXT("A component and an offset"), TurnedPoint->GetInteractionLocation(), FVector(0.0, 60.0, 0.0));

	// An offset alone: the actor's space.
	TurnedPoint->SetPoint(nullptr, NAME_None, FVector(0.0, 0.0, 80.0));
	TestPlace(TEXT("An offset alone, up"), TurnedPoint->GetInteractionLocation(), FVector(0.0, 0.0, 80.0));
	TurnedPoint->SetPoint(nullptr, NAME_None, FVector(30.0, 0.0, 0.0));
	TestPlace(TEXT("An offset alone, forward"), TurnedPoint->GetInteractionLocation(), FVector(0.0, 30.0, 0.0));

	// Read live: the owner moved, the place moved with it.
	Boxed->SetActorLocation(FVector(2000.0, 0.0, 0.0));
	TestPlace(TEXT("The owner moved"), BoxedPoint->GetInteractionLocation(), FVector(2000.0, 0.0, 200.0));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
