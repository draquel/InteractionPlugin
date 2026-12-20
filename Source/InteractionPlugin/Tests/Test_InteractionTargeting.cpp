#include "Misc/AutomationTest.h"
#include "Components/InteractableComponent.h"
#include "Components/InteractionComponent.h"
#include "GameFramework/Pawn.h"
#include "InteractionTestHelpers.h"
#include "Types/InteractionTargeting.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

// ---------------------------------------------------------------------------
// The aim-first choice among the points in reach (the vehicle plan's P3a, D296), on hand-built candidates: no world, the
// points are bare components used as identities. Aim decides among the points inside the cone, nearness among the ones
// within the close reach when the cone is empty, the current target is kept unless another clearly beats it, and equal
// candidates always resolve the same way.
// ---------------------------------------------------------------------------
namespace InteractionTargetingTestHelpers
{
	UInteractableComponent* MakePoint()
	{
		return NewObject<UInteractableComponent>(GetTransientPackage());
	}

	FInteractionCandidate Candidate(UInteractableComponent* Point, float AngleDegrees, float Distance, const TCHAR* Key,
		int32 Priority = 0, const FInteractionTargetingSettings& Settings = FInteractionTargetingSettings())
	{
		FInteractionCandidate Out;
		Out.Point = Point;
		Out.AngleDegrees = AngleDegrees;
		Out.Distance = Distance;
		Out.Score = InteractionTargeting::DefaultScore(AngleDegrees, Priority, Settings);
		Out.SortKey = Key;
		return Out;
	}

	/** The chosen point, or null. */
	UInteractableComponent* Chosen(const TArray<FInteractionCandidate>& InReach, const UInteractableComponent* Current,
		const FInteractionTargetingSettings& Settings = FInteractionTargetingSettings())
	{
		const int32 Index = InteractionTargeting::Choose(InReach, Current, Settings);
		return InReach.IsValidIndex(Index) ? InReach[Index].Point : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingAimBeatsNearnessTest,
	"Interaction.Targeting.AimBeatsNearness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingAimBeatsNearnessTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTargetingTestHelpers;
	UInteractableComponent* A = MakePoint();
	UInteractableComponent* B = MakePoint();
	TestTrue(TEXT("The point nearer the view's centre wins although the other is nearer the pawn"),
		Chosen({ Candidate(A, 5.0f, 380.0f, TEXT("A")), Candidate(B, 20.0f, 100.0f, TEXT("B")) }, nullptr) == A);
	TestTrue(TEXT("A point outside the cone loses to the one inside it"),
		Chosen({ Candidate(A, 26.0f, 380.0f, TEXT("A")), Candidate(B, 20.0f, 100.0f, TEXT("B")) }, nullptr) == B);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingCloseReachTest,
	"Interaction.Targeting.CloseReach",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingCloseReachTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTargetingTestHelpers;
	UInteractableComponent* A = MakePoint();
	UInteractableComponent* B = MakePoint();
	TestTrue(TEXT("With nothing in the cone, the point within the close reach wins and the one beyond it does not"),
		Chosen({ Candidate(A, 60.0f, 140.0f, TEXT("A")), Candidate(B, 40.0f, 160.0f, TEXT("B")) }, nullptr) == A);
	TestTrue(TEXT("Of two within the close reach the nearer wins, whatever their angles"),
		Chosen({ Candidate(A, 60.0f, 140.0f, TEXT("A")), Candidate(B, 90.0f, 80.0f, TEXT("B")) }, nullptr) == B);
	TestNull(TEXT("Nothing in the cone and nothing within the close reach: no target"),
		Chosen({ Candidate(A, 60.0f, 151.0f, TEXT("A")), Candidate(B, 40.0f, 160.0f, TEXT("B")) }, nullptr));
	TestTrue(TEXT("A point behind the view but within the close reach is chosen by nearness"),
		Chosen({ Candidate(A, 170.0f, 100.0f, TEXT("A")) }, nullptr) == A);
	TestNull(TEXT("No candidates: no target"), Chosen({}, nullptr));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingStickTest,
	"Interaction.Targeting.Stick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingStickTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTargetingTestHelpers;
	UInteractableComponent* A = MakePoint();
	UInteractableComponent* B = MakePoint();
	// By aim: the margin is 4 degrees.
	TestTrue(TEXT("A challenger 3 degrees better does not take the target"),
		Chosen({ Candidate(A, 10.0f, 300.0f, TEXT("A")), Candidate(B, 7.0f, 300.0f, TEXT("B")) }, A) == A);
	TestTrue(TEXT("A challenger 4.1 degrees better takes it"),
		Chosen({ Candidate(A, 10.0f, 300.0f, TEXT("A")), Candidate(B, 5.9f, 300.0f, TEXT("B")) }, A) == B);
	// By nearness: the margin is 25 uu.
	TestTrue(TEXT("A challenger 20 uu nearer does not take the target"),
		Chosen({ Candidate(A, 60.0f, 120.0f, TEXT("A")), Candidate(B, 60.0f, 100.0f, TEXT("B")) }, A) == A);
	TestTrue(TEXT("A challenger 26 uu nearer takes it"),
		Chosen({ Candidate(A, 60.0f, 120.0f, TEXT("A")), Candidate(B, 60.0f, 94.0f, TEXT("B")) }, A) == B);
	// The current target is kept only while it would still be chosen from.
	TestNull(TEXT("A current target outside the cone and beyond the close reach is dropped"),
		Chosen({ Candidate(A, 60.0f, 300.0f, TEXT("A")) }, A));
	TestTrue(TEXT("A point that comes into the cone takes the target from one held by nearness at once"),
		Chosen({ Candidate(A, 60.0f, 50.0f, TEXT("A")), Candidate(B, 24.0f, 390.0f, TEXT("B")) }, A) == B);
	TestTrue(TEXT("A current target that is no candidate any more gives no advantage"),
		Chosen({ Candidate(B, 20.0f, 300.0f, TEXT("B")) }, A) == B);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingPriorityTest,
	"Interaction.Targeting.Priority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingPriorityTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTargetingTestHelpers;
	UInteractableComponent* A = MakePoint();
	UInteractableComponent* B = MakePoint();
	const FInteractionTargetingSettings Settings;
	TestEqual(TEXT("The default score is the angle less 2 degrees a step of priority, negated"),
		InteractionTargeting::DefaultScore(13.0f, 2, Settings), -9.0f);
	TestTrue(TEXT("Two steps of priority outweigh 3 degrees"),
		Chosen({ Candidate(A, 10.0f, 300.0f, TEXT("A"), 0), Candidate(B, 13.0f, 300.0f, TEXT("B"), 2) }, nullptr) == B);
	TestTrue(TEXT("Priority does not bring a point into the cone: the cone tests the angle itself"),
		Chosen({ Candidate(A, 10.0f, 300.0f, TEXT("A"), 0), Candidate(B, 28.0f, 300.0f, TEXT("B"), 5) }, nullptr) == A);
	TestTrue(TEXT("Priority does not count in the choice by nearness"),
		Chosen({ Candidate(A, 60.0f, 100.0f, TEXT("A"), 0), Candidate(B, 60.0f, 140.0f, TEXT("B"), 9) }, nullptr) == A);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingTiesTest,
	"Interaction.Targeting.Ties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingTiesTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTargetingTestHelpers;
	UInteractableComponent* A = MakePoint();
	UInteractableComponent* B = MakePoint();
	// Two points left at the same place: the same one wins on every pass, in either order, by aim and by nearness.
	for (int32 Pass = 0; Pass < 10; ++Pass)
	{
		const bool bSwap = (Pass % 2) == 1;
		for (const float Angle : { 10.0f, 60.0f })
		{
			TArray<FInteractionCandidate> InReach = { Candidate(A, Angle, 100.0f, TEXT("A")), Candidate(B, Angle, 100.0f, TEXT("B")) };
			if (bSwap)
			{
				InReach.Swap(0, 1);
			}
			TestTrue(FString::Printf(TEXT("Pass %d at %.0f degrees: the key that sorts first wins"), Pass, Angle), Chosen(InReach, nullptr) == A);
			TestTrue(FString::Printf(TEXT("Pass %d at %.0f degrees: the current target wins the tie"), Pass, Angle), Chosen(InReach, B) == B);
		}
	}
	TestTrue(TEXT("Equal scores go to the nearer point before the key"),
		Chosen({ Candidate(A, 10.0f, 200.0f, TEXT("A")), Candidate(B, 10.0f, 150.0f, TEXT("B")) }, nullptr) == B);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingAngleTest,
	"Interaction.Targeting.Angle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingAngleTest::RunTest(const FString& Parameters)
{
	const FVector View(100.0, 0.0, 50.0);
	const FVector Forward = FVector::ForwardVector;
	TestEqual(TEXT("Straight ahead is 0 degrees"), InteractionTargeting::AngleTo(View, Forward, View + FVector(300.0, 0.0, 0.0)), 0.0f, 0.01f);
	TestEqual(TEXT("To the side is 90 degrees"), InteractionTargeting::AngleTo(View, Forward, View + FVector(0.0, 300.0, 0.0)), 90.0f, 0.01f);
	TestEqual(TEXT("Behind is 180 degrees"), InteractionTargeting::AngleTo(View, Forward, View + FVector(-300.0, 0.0, 0.0)), 180.0f, 0.01f);
	TestEqual(TEXT("45 degrees up"), InteractionTargeting::AngleTo(View, Forward, View + FVector(100.0, 0.0, 100.0)), 45.0f, 0.01f);
	const float AtView = InteractionTargeting::AngleTo(View, Forward, View);
	TestTrue(TEXT("A point at the view's own location is 180 degrees, not NaN"), FMath::IsFinite(AtView) && FMath::IsNearlyEqual(AtView, 180.0f, 0.01f));
	const float NoDirection = InteractionTargeting::AngleTo(View, FVector::ZeroVector, View + FVector(300.0, 0.0, 0.0));
	TestTrue(TEXT("A view with no direction is 180 degrees, not NaN"), FMath::IsFinite(NoDirection) && FMath::IsNearlyEqual(NoDirection, 180.0f, 0.01f));
	return true;
}

namespace InteractionTargetingTestHelpers
{
	using namespace InteractionTestHelpers;

	/** An actor at Location with the engine's blocking cube at its root and one point (at the cube's centre) with a Use option. */
	UInteractableComponent* SpawnCubeTarget(UWorld* World, const FVector& Location, int32& Calls, AActor*& OutActor)
	{
		UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, Location, false, OutActor);
		AddBlockingCube(OutActor, FVector::ZeroVector);
		GiveUseOption(Point, Calls);
		return Point;
	}

	/** A blocking slab 10 uu thick whose face toward -X is at FaceX, 300 uu wide and tall, with no interactable. */
	AActor* SpawnSlab(UWorld* World, double FaceX)
	{
		AActor* Slab = nullptr;
		SpawnWith<USceneComponent>(World, FVector(FaceX + 5.0, 0.0, 0.0), false, Slab);
		AddBlockingCube(Slab, FVector::ZeroVector, FVector(0.1, 3.0, 3.0));
		return Slab;
	}
}

// ---------------------------------------------------------------------------
// A detection pass through the component: the interactor has no player, so its view is its own place and forward vector.
// Of the points in reach the one it faces is the target, although another is much nearer.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingDetectionTest,
	"Interaction.Targeting.Detection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingDetectionTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTargetingTestHelpers;
	if (!TestNotNull(TEXT("The engine's cube mesh"), LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"))))
	{
		return true;
	}
	FWorldScope Scope(TEXT("InteractionTargetingDetectionTest"));
	UWorld* World = Scope.World;
	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player, 400.0f);
	UInteractionEventRecorder* Events = Record(Interaction);

	int32 Calls = 0;
	AActor* AheadActor = nullptr;
	AActor* SideActor = nullptr;
	UInteractableComponent* Ahead = SpawnCubeTarget(World, FVector(350.0, 0.0, 0.0), Calls, AheadActor);
	// 120 uu away, 80 degrees off the forward vector.
	UInteractableComponent* Side = SpawnCubeTarget(World, FVector(20.8, 118.2, 0.0), Calls, SideActor);

	Interaction->RefreshDetection();
	TestTrue(TEXT("Both points are in reach"), Interaction->NearbyInteractables.Contains(Ahead) && Interaction->NearbyInteractables.Contains(Side));
	TestTrue(TEXT("The point faced is the target, although the other is nearer"), Interaction->CurrentBestTarget.Get() == Ahead);
	TestTrue(TEXT("One found event, for the point faced"), Events->Found.Num() == 1 && Events->Found[0].Get() == Ahead && Events->Lost.Num() == 0);

	// The nearer one 30 degrees off and 100 uu away: just outside the cone, so aim still decides.
	SideActor->SetActorLocation(FVector(86.6, 50.0, 0.0));
	Interaction->RefreshDetection();
	TestTrue(TEXT("A nearer point 30 degrees off does not take the target"), Interaction->CurrentBestTarget.Get() == Ahead);
	TestEqual(TEXT("No event for an unchanged target"), Events->Found.Num() + Events->Lost.Num(), 1);

	// Nothing faced: the nearest point within the close reach.
	AheadActor->SetActorLocation(FVector(0.0, -350.0, 0.0));
	Interaction->RefreshDetection();
	TestTrue(TEXT("With nothing in the cone the point within arm's reach is the target"), Interaction->CurrentBestTarget.Get() == Side);
	TestTrue(TEXT("Lost the one, found the other"), Events->Lost.Num() == 1 && Events->Lost[0].Get() == Ahead && Events->Found.Num() == 2 && Events->Found[1].Get() == Side);

	// The interact key takes the current target.
	TestEqual(TEXT("TryInteract uses the target"), static_cast<int32>(Interaction->TryInteract(CGFGameplayTags::Interaction_Type_Use)), static_cast<int32>(EInteractionResult::Success));
	TestEqual(TEXT("One handler ran"), Calls, 1);

	// A point beyond the range is not in reach, whatever detection's shapes overlap.
	SideActor->SetActorLocation(FVector(430.0, 0.0, 0.0));
	Interaction->RefreshDetection();
	TestFalse(TEXT("A point 430 uu away is not in reach at range 400"), Interaction->NearbyInteractables.Contains(Side));
	return true;
}

// ---------------------------------------------------------------------------
// Only the world hides a point: a wall does; the point's own actor, a pawn and another interactable do not; and a hit
// within the slack of the point's owner's bounds (a body that belongs to another actor) does not.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingSightTest,
	"Interaction.Targeting.Sight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingSightTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTargetingTestHelpers;
	if (!TestNotNull(TEXT("The engine's cube mesh"), LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"))))
	{
		return true;
	}
	FWorldScope Scope(TEXT("InteractionTargetingSightTest"));
	UWorld* World = Scope.World;
	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player, 400.0f);
	int32 Calls = 0;
	AActor* TargetActor = nullptr;
	// The target's cube spans x 250 to 350; its point is the cube's centre, so its own cube is between the eyes and it.
	UInteractableComponent* Target = SpawnCubeTarget(World, FVector(300.0, 0.0, 0.0), Calls, TargetActor);
	auto InReach = [Interaction, Target]()
	{
		Interaction->RefreshDetection();
		return Interaction->NearbyInteractables.Contains(Target);
	};

	TestTrue(TEXT("The point's own blocking cube does not hide it"), Interaction->CanSeePoint(Target) && InReach());

	AActor* Wall = SpawnSlab(World, 150.0);
	TestFalse(TEXT("A wall between hides the point"), Interaction->CanSeePoint(Target));
	TestFalse(TEXT("A hidden point is not in reach"), InReach());
	TestNull(TEXT("And is no target"), Interaction->CurrentBestTarget.Get());
	World->DestroyActor(Wall);
	TestTrue(TEXT("The wall gone, the point is seen again"), InReach());

	// A pawn in the way.
	APawn* Pawn = World->SpawnActor<APawn>(FVector(150.0, 0.0, 0.0), FRotator::ZeroRotator);
	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn, TEXT("Root"));
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	Pawn->SetActorLocation(FVector(150.0, 0.0, 0.0));
	AddBlockingCube(Pawn, FVector::ZeroVector);
	TestTrue(TEXT("A pawn between does not hide the point"), Interaction->CanSeePoint(Target) && InReach());
	World->DestroyActor(Pawn);

	// Another interactable in the way.
	int32 OtherCalls = 0;
	AActor* OtherActor = nullptr;
	SpawnCubeTarget(World, FVector(150.0, 0.0, 0.0), OtherCalls, OtherActor);
	TestTrue(TEXT("Another interactable between does not hide the point"), Interaction->CanSeePoint(Target) && InReach());
	// A pawn and an interactable and then a wall: the trace goes on past the first two and stops at the wall.
	AActor* WallBehind = SpawnSlab(World, 215.0);
	TestFalse(TEXT("A wall behind what the trace skips still hides the point"), Interaction->CanSeePoint(Target));
	World->DestroyActor(WallBehind);
	World->DestroyActor(OtherActor);

	// A body that belongs to another actor: a blocking face 15 uu outside the owner's bounds is within the 20 uu slack.
	AActor* Near = SpawnSlab(World, 235.0);
	TestTrue(TEXT("A blocking face 15 uu outside the owner's bounds does not hide the point"), Interaction->CanSeePoint(Target) && InReach());
	World->DestroyActor(Near);
	AActor* Clear = SpawnSlab(World, 210.0);
	TestFalse(TEXT("A blocking face 40 uu outside the owner's bounds hides the point"), Interaction->CanSeePoint(Target));
	World->DestroyActor(Clear);

	// An owner with no colliding component: the slack is a ball round the point.
	AActor* BareActor = nullptr;
	UInteractableComponent* Bare = SpawnWith<UInteractableComponent>(World, FVector(0.0, 300.0, 0.0), false, BareActor);
	TestTrue(TEXT("A point with nothing in the way is seen"), Interaction->CanSeePoint(Bare));
	AActor* BareNear = nullptr;
	SpawnWith<USceneComponent>(World, FVector(0.0, 290.0, 0.0), false, BareNear);
	AddBlockingCube(BareNear, FVector::ZeroVector, FVector(3.0, 0.1, 3.0));
	TestTrue(TEXT("A blocking face 15 uu before a point with no bounds does not hide it"), Interaction->CanSeePoint(Bare));
	BareNear->SetActorLocation(FVector(0.0, 265.0, 0.0));
	TestFalse(TEXT("A blocking face 40 uu before it does"), Interaction->CanSeePoint(Bare));
	TestFalse(TEXT("No point is not seen"), Interaction->CanSeePoint(nullptr));
	return true;
}

// ---------------------------------------------------------------------------
// The target dies or is disabled while it is the target: one lost event (with no point when the component is gone), and
// the pass goes on to the next target.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingTargetDiesTest,
	"Interaction.Targeting.TargetDies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingTargetDiesTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTargetingTestHelpers;
	if (!TestNotNull(TEXT("The engine's cube mesh"), LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"))))
	{
		return true;
	}
	FWorldScope Scope(TEXT("InteractionTargetingTargetDiesTest"));
	UWorld* World = Scope.World;
	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player, 400.0f);
	UInteractionEventRecorder* Events = Record(Interaction);
	int32 Calls = 0;
	AActor* FirstActor = nullptr;
	AActor* SecondActor = nullptr;
	UInteractableComponent* First = SpawnCubeTarget(World, FVector(300.0, 0.0, 0.0), Calls, FirstActor);
	// 18 degrees off: in the cone, behind the first in the choice.
	UInteractableComponent* Second = SpawnCubeTarget(World, FVector(300.0, 100.0, 0.0), Calls, SecondActor);

	Interaction->RefreshDetection();
	TestTrue(TEXT("The first point is the target"), Interaction->CurrentBestTarget.Get() == First && Events->Found.Num() == 1);

	// Its actor is destroyed (another player picked the item up).
	World->DestroyActor(FirstActor);
	TestEqual(TEXT("TryInteract with a dead target is Failed"), static_cast<int32>(Interaction->TryInteract(CGFGameplayTags::Interaction_Type_Use)), static_cast<int32>(EInteractionResult::Failed));
	Interaction->RefreshDetection();
	TestTrue(TEXT("One lost event, with no point"), Events->Lost.Num() == 1 && Events->LostWithoutPoint == 1);
	TestTrue(TEXT("The next point is the target, with one found event"), Interaction->CurrentBestTarget.Get() == Second && Events->Found.Num() == 2 && Events->Found[1].Get() == Second);
	Interaction->RefreshDetection();
	TestEqual(TEXT("A further pass fires nothing"), Events->Lost.Num() + Events->Found.Num(), 3);

	// The target is disabled.
	Second->bIsEnabled = false;
	Interaction->RefreshDetection();
	TestTrue(TEXT("One lost event carrying the point"), Events->Lost.Num() == 2 && Events->Lost[1].Get() == Second && Events->LostWithoutPoint == 1);
	TestNull(TEXT("No target is left"), Interaction->CurrentBestTarget.Get());

	// The only target destroyed: the lost event still fires, once.
	Second->bIsEnabled = true;
	Interaction->RefreshDetection();
	TestTrue(TEXT("Enabled again it is the target"), Interaction->CurrentBestTarget.Get() == Second);
	World->DestroyActor(SecondActor);
	Interaction->RefreshDetection();
	Interaction->RefreshDetection();
	TestTrue(TEXT("The last target destroyed: one more lost event with no point, and no target"),
		Events->Lost.Num() == 3 && Events->LostWithoutPoint == 2 && Interaction->CurrentBestTarget.Get() == nullptr);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
