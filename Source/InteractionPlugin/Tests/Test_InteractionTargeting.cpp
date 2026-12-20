#include "Misc/AutomationTest.h"
#include "Components/InteractableComponent.h"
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

#endif // WITH_DEV_AUTOMATION_TESTS
