#include "Misc/AutomationTest.h"
#include "Components/InteractableComponent.h"
#include "Components/InteractionComponent.h"
#include "InteractionTestHelpers.h"
#include "UI/InteractionPromptWidget.h"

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

// ---------------------------------------------------------------------------
// The prompt's place on screen stays a padding inside the viewport, whatever the point projects to.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPointsPromptClampTest,
	"Interaction.Points.PromptClamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPointsPromptClampTest::RunTest(const FString& Parameters)
{
	const FVector2D Viewport(1920.0, 1080.0);
	TestEqual(TEXT("A place inside the viewport is unchanged"),
		UInteractionPromptWidget::ClampToViewport(FVector2D(960.0, 540.0), Viewport, 64.0f), FVector2D(960.0, 540.0));
	TestEqual(TEXT("A place off two edges comes back to the padding"),
		UInteractionPromptWidget::ClampToViewport(FVector2D(-50.0, 2000.0), Viewport, 64.0f), FVector2D(64.0, 1016.0));
	TestEqual(TEXT("A place on the padding stays"),
		UInteractionPromptWidget::ClampToViewport(FVector2D(1856.0, 64.0), Viewport, 64.0f), FVector2D(1856.0, 64.0));
	const FVector2D Small(100.0, 100.0);
	TestEqual(TEXT("A viewport smaller than twice the padding gives its centre"),
		UInteractionPromptWidget::ClampToViewport(FVector2D(960.0, 540.0), Small, 64.0f), FVector2D(50.0, 50.0));
	TestEqual(TEXT("And for a place off its other corner"),
		UInteractionPromptWidget::ClampToViewport(FVector2D(-500.0, -500.0), Small, 64.0f), FVector2D(50.0, 50.0));
	return true;
}

// ---------------------------------------------------------------------------
// Two points on one actor are two things to use: a request for each runs that point's handler alone, on the server, and
// a point that is disabled or refuses this interactor leaves its sibling the target.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPointsTwoOnOneActorTest,
	"Interaction.Points.TwoOnOneActor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPointsTwoOnOneActorTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionPointsTwoOnOneActorTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	// One actor 300 uu ahead with a colliding cube (detection finds actors by their shapes) and a point 80 uu to each side.
	AActor* Car = World->SpawnActor<AActor>(FVector(300.0, 0.0, 0.0), FRotator::ZeroRotator);
	USceneComponent* Root = NewObject<USceneComponent>(Car, TEXT("Root"));
	Car->SetRootComponent(Root);
	Root->RegisterComponent();
	Car->SetActorLocation(FVector(300.0, 0.0, 0.0));
	if (!TestNotNull(TEXT("The engine's cube mesh"), AddBlockingCube(Car, FVector::ZeroVector)))
	{
		return true;
	}
	UInteractableComponent* P1 = AddComponent<UInteractableComponent>(Car, TEXT("P1"));
	UInteractableComponent* P2 = AddComponent<UInteractableComponent>(Car, TEXT("P2"));
	P1->SetPoint(nullptr, NAME_None, FVector(0.0, -80.0, 0.0));
	P2->SetPoint(nullptr, NAME_None, FVector(0.0, 80.0, 0.0));
	int32 Calls1 = 0;
	int32 Calls2 = 0;
	GiveUseOption(P1, Calls1);
	GiveUseOption(P2, Calls2);

	AActor* ServerPlayer = nullptr;
	AActor* ClientPlayer = nullptr;
	UInteractionComponent* Server = SpawnInteractor(World, FVector::ZeroVector, false, ServerPlayer);
	UInteractionComponent* Client = SpawnInteractor(World, FVector::ZeroVector, true, ClientPlayer);

	// Each request names its point: the client's goes to the server, and the server runs that point's handler alone.
	TestEqual(TEXT("The client's request for P1 is InProgress"), static_cast<int32>(Client->TryInteractWithPoint(P1, Use)), static_cast<int32>(EInteractionResult::InProgress));
	TestEqual(TEXT("Nothing ran on the client"), Calls1 + Calls2, 0);
	TestTrue(TEXT("The request for P1 reached the server"), RequestOnServer(Server, P1, Use));
	TestTrue(TEXT("P1's handler ran alone"), Calls1 == 1 && Calls2 == 0);
	TestTrue(TEXT("The request for P2 reached the server"), RequestOnServer(Server, P2, Use));
	TestTrue(TEXT("P2's handler ran alone"), Calls1 == 1 && Calls2 == 1);

	// The two are equally off the view's centre and equally far: the same one is the target on every pass.
	Server->RefreshDetection();
	TestEqual(TEXT("Both points are in reach"), Server->NearbyInteractables.Num(), 2);
	TestTrue(TEXT("Of two equal points the one whose name sorts first is the target"), Server->CurrentBestTarget.Get() == P1);
	TestTrue(TEXT("The target's actor"), Server->GetCurrentTargetActor() == Car);

	// A disabled point leaves its sibling the target, for detection and for a request by actor.
	P1->bIsEnabled = false;
	Server->RefreshDetection();
	TestTrue(TEXT("With P1 disabled the pass targets P2"), Server->CurrentBestTarget.Get() == P2);
	TestTrue(TEXT("With P1 disabled a request by actor finds P2"), Server->FindPointOn(Car) == P2);
	P1->bIsEnabled = true;

	// A point that refuses this interactor (an occupied seat) leaves its sibling the target; another interactor still gets it.
	P1->CanInteractHandler = [ServerPlayer](AActor* Interactor, const FInteractionContext&) { return Interactor != ServerPlayer; };
	Server->RefreshDetection();
	TestTrue(TEXT("With P1 refusing this interactor the pass targets P2"), Server->CurrentBestTarget.Get() == P2);
	UInteractionEventRecorder* ServerEvents = Record(Server);
	RequestOnServer(Server, P1, Use);
	TestTrue(TEXT("The server answered NotAllowed"), ServerEvents->Failed.Num() == 1 && ServerEvents->Failed[0] == EInteractionResult::NotAllowed);
	TestTrue(TEXT("No handler ran for the refusal"), Calls1 == 1 && Calls2 == 1);
	return true;
}

// ---------------------------------------------------------------------------
// The server measures the range to the point, not to the actor's origin, with its 10% tolerance; the client with none.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPointsServerRangeToPointTest,
	"Interaction.Points.ServerRangeToPoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPointsServerRangeToPointTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionPointsServerRangeTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	AActor* ServerPlayer = nullptr;
	AActor* ClientPlayer = nullptr;
	UInteractionComponent* Server = SpawnInteractor(World, FVector::ZeroVector, false, ServerPlayer, 400.0f);
	UInteractionComponent* Client = SpawnInteractor(World, FVector::ZeroVector, true, ClientPlayer, 400.0f);
	UInteractionEventRecorder* ServerEvents = Record(Server);

	// The actor's origin is 900 uu away, its point 300: in range.
	AActor* FarActor = nullptr;
	UInteractableComponent* NearPoint = SpawnWith<UInteractableComponent>(World, FVector(900.0, 0.0, 0.0), false, FarActor);
	NearPoint->SetPoint(nullptr, NAME_None, FVector(-600.0, 0.0, 0.0));
	int32 NearCalls = 0;
	GiveUseOption(NearPoint, NearCalls);
	TestTrue(TEXT("The request reached the server"), RequestOnServer(Server, NearPoint, Use));
	TestEqual(TEXT("A point in range on an actor whose origin is out of range is accepted"), NearCalls, 1);

	// The actor's origin is 300 uu away, its point 900: out of range.
	AActor* NearActor = nullptr;
	UInteractableComponent* FarPoint = SpawnWith<UInteractableComponent>(World, FVector(300.0, 0.0, 0.0), false, NearActor);
	FarPoint->SetPoint(nullptr, NAME_None, FVector(600.0, 0.0, 0.0));
	int32 FarCalls = 0;
	GiveUseOption(FarPoint, FarCalls);
	RequestOnServer(Server, FarPoint, Use);
	TestEqual(TEXT("A point out of range on an actor whose origin is in range runs nothing"), FarCalls, 0);
	TestTrue(TEXT("The server answered OutOfRange"), ServerEvents->Failed.Num() == 1 && ServerEvents->Failed[0] == EInteractionResult::OutOfRange);

	// 430 uu: inside the server's 10% tolerance, outside the client's own check.
	FarPoint->SetPoint(nullptr, NAME_None, FVector(130.0, 0.0, 0.0));
	TestEqual(TEXT("The client refuses a point 430 uu away itself"), static_cast<int32>(Client->TryInteractWithPoint(FarPoint, Use)), static_cast<int32>(EInteractionResult::Failed));
	RequestOnServer(Server, FarPoint, Use);
	TestEqual(TEXT("The server accepts a point 430 uu away (range 400, tolerance 1.1)"), FarCalls, 1);
	FarPoint->SetPoint(nullptr, NAME_None, FVector(141.0, 0.0, 0.0));
	RequestOnServer(Server, FarPoint, Use);
	TestEqual(TEXT("The server refuses a point 441 uu away"), FarCalls, 1);
	return true;
}

// ---------------------------------------------------------------------------
// A request whose point does not resolve (it was destroyed, or it is not addressable over the network, so the server
// receives none) is Failed and runs nothing, and its answer ends the client's channel.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPointsUnresolvedIsFailedTest,
	"Interaction.Points.UnresolvedIsFailed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPointsUnresolvedIsFailedTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionPointsUnresolvedTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	AActor* ServerPlayer = nullptr;
	AActor* ClientPlayer = nullptr;
	UInteractionComponent* Server = SpawnInteractor(World, FVector::ZeroVector, false, ServerPlayer);
	UInteractionComponent* Client = SpawnInteractor(World, FVector::ZeroVector, true, ClientPlayer);
	UInteractionEventRecorder* ServerEvents = Record(Server);

	TestTrue(TEXT("An instant request with no point is delivered"), RequestOnServer(Server, nullptr, Use));
	TestTrue(TEXT("The server answered Failed"), ServerEvents->Failed.Num() == 1 && ServerEvents->Failed[0] == EInteractionResult::Failed);
	TestTrue(TEXT("A channel start with no point is delivered"), StartOnServer(Server, nullptr, Use, 1.0f));
	TestEqual(TEXT("It starts no server channel"), State(Server), static_cast<int32>(EChanneledState::Idle));
	TestTrue(TEXT("The server answered Failed again"), ServerEvents->Failed.Num() == 2 && ServerEvents->Failed[1] == EInteractionResult::Failed);
	TestEqual(TEXT("The client's own request with no point is Failed"), static_cast<int32>(Client->TryInteractWithPoint(nullptr, Use)), static_cast<int32>(EInteractionResult::Failed));
	TestEqual(TEXT("A request by an actor with no point is Failed"), static_cast<int32>(Client->TryInteractWith(ServerPlayer, Use)), static_cast<int32>(EInteractionResult::Failed));

	// The client is channeling a real point; the server's answer names none (the point did not resolve there).
	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(300.0, 0.0, 0.0), false, Target);
	int32 Calls = 0;
	GiveUseOption(Point, Calls, 1.0f);
	TestEqual(TEXT("The client's channel starts"), static_cast<int32>(Client->StartChanneledInteraction(Point, Use, 1.0f)), static_cast<int32>(EInteractionResult::InProgress));
	Tick(Client, 0.3f);
	TestTrue(TEXT("The answer is delivered"), AnswerClient(Client, nullptr, Use, EInteractionResult::Failed));
	TestEqual(TEXT("An answer with no point ends the client's channel"), State(Client), static_cast<int32>(EChanneledState::Idle));
	TestEqual(TEXT("No handler ran"), Calls, 0);
	return true;
}

// ---------------------------------------------------------------------------
// A request by actor is for scripts and for the server: it skips the cone, the sight rule and the close reach, so it
// works with the interactor facing away and a wall between, on a machine with no camera.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPointsActorRequestTest,
	"Interaction.Points.ActorRequest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPointsActorRequestTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionPointsActorRequestTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	// The interactor faces away from the target, which is 300 uu behind it, with a wall half way.
	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player, 400.0f, FRotator(0.0, 180.0, 0.0));
	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(300.0, 0.0, 0.0), false, Target);
	if (!TestNotNull(TEXT("The engine's cube mesh"), AddBlockingCube(Target, FVector::ZeroVector)))
	{
		return true;
	}
	int32 Calls = 0;
	GiveUseOption(Point, Calls);
	AActor* Wall = nullptr;
	SpawnWith<USceneComponent>(World, FVector(150.0, 0.0, 0.0), false, Wall);
	AddBlockingCube(Wall, FVector::ZeroVector, FVector(0.2, 4.0, 4.0));

	TestFalse(TEXT("The wall hides the point"), Interaction->CanSeePoint(Point));
	Interaction->RefreshDetection();
	TestNull(TEXT("Detection has no target behind the interactor's back and a wall"), Interaction->CurrentBestTarget.Get());
	TestTrue(TEXT("A request by actor finds the actor's point"), Interaction->FindPointOn(Target) == Point);
	TestEqual(TEXT("A request by actor succeeds"), static_cast<int32>(Interaction->TryInteractWith(Target, Use)), static_cast<int32>(EInteractionResult::Success));
	TestEqual(TEXT("Its handler ran"), Calls, 1);
	return true;
}

// ---------------------------------------------------------------------------
// A request by actor, on an actor with several points, takes one the request check allows: not the point nearest
// the view when that one is out of range or refuses the interactor and another would answer.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPointsActorRequestUsableTest,
	"Interaction.Points.ActorRequestTakesUsablePoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPointsActorRequestUsableTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionPointsActorRequestUsableTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	// The interactor looks along +X with a range of 400.
	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player, 400.0f);

	// One actor, two points: Far is straight ahead and out of range (600 uu), Side is 34 degrees off and in range (361 uu).
	AActor* Target = nullptr;
	UInteractableComponent* Far = SpawnWith<UInteractableComponent>(World, FVector(300.0, 0.0, 0.0), false, Target);
	Far->SetPoint(AddMarker(Target, FVector(300.0, 0.0, 0.0), TEXT("FarMarker")));
	UInteractableComponent* Side = AddComponent<UInteractableComponent>(Target, TEXT("Side"));
	Side->SetPoint(AddMarker(Target, FVector(0.0, 200.0, 0.0), TEXT("SideMarker")));
	int32 FarCalls = 0;
	int32 SideCalls = 0;
	GiveUseOption(Far, FarCalls);
	GiveUseOption(Side, SideCalls);

	TestTrue(TEXT("Out of range ahead, in range to the side: the request by actor takes the point in range"), Interaction->FindPointOn(Target) == Side);
	TestEqual(TEXT("The request by actor succeeds"), static_cast<int32>(Interaction->TryInteractWith(Target, Use)), static_cast<int32>(EInteractionResult::Success));
	TestEqual(TEXT("The point in range answered"), SideCalls, 1);
	TestEqual(TEXT("The point out of range did not"), FarCalls, 0);

	// Both in range now (Far at 350 uu, still straight ahead), and Far refuses this interactor.
	Far->SetPoint(AddMarker(Target, FVector(50.0, 0.0, 0.0), TEXT("NearMarker")));
	TestTrue(TEXT("Both usable: the point nearest the view"), Interaction->FindPointOn(Target) == Far);
	Far->CanInteractHandler = [](AActor*, const FInteractionContext&) { return false; };
	TestTrue(TEXT("The point ahead refuses: the request by actor takes the one that allows"), Interaction->FindPointOn(Target) == Side);
	TestEqual(TEXT("The request by actor succeeds again"), static_cast<int32>(Interaction->TryInteractWith(Target, Use)), static_cast<int32>(EInteractionResult::Success));
	TestEqual(TEXT("The allowing point answered"), SideCalls, 2);

	// Neither usable: the point nearest the view, and the request is refused.
	Side->CanInteractHandler = [](AActor*, const FInteractionContext&) { return false; };
	TestTrue(TEXT("None usable: the point nearest the view"), Interaction->FindPointOn(Target) == Far);
	TestEqual(TEXT("The request is refused"), static_cast<int32>(Interaction->TryInteractWith(Target, Use)), static_cast<int32>(EInteractionResult::Failed));
	TestEqual(TEXT("No handler ran"), FarCalls + SideCalls, 2);
	return true;
}

// ---------------------------------------------------------------------------
// A point rides its component: the server's channel is cancelled by the distance to the point, not to the owner's origin.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPointsMovingPointTest,
	"Interaction.Points.MovingPoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPointsMovingPointTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionPointsMovingPointTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	AActor* ServerPlayer = nullptr;
	UInteractionComponent* Server = SpawnInteractor(World, FVector::ZeroVector, false, ServerPlayer, 400.0f);

	// The point leaves: its marker moves from 300 to 900 uu during the channel, the owner's origin stays at 300.
	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(300.0, 0.0, 0.0), false, Target);
	USceneComponent* Marker = AddMarker(Target, FVector::ZeroVector);
	Point->SetPoint(Marker);
	int32 Calls = 0;
	GiveUseOption(Point, Calls, 1.0f);
	TestTrue(TEXT("The server channels"), StartOnServer(Server, Point, Use, 1.0f) && Server->ChanneledState == EChanneledState::Channeling);
	Tick(Server, 0.2f);
	TestEqual(TEXT("Still channeling with the point in range"), State(Server), static_cast<int32>(EChanneledState::Channeling));
	Marker->SetRelativeLocation(FVector(600.0, 0.0, 0.0));
	Tick(Server, 0.2f);
	TestEqual(TEXT("The point moved out of range: the channel is cancelled"), State(Server), static_cast<int32>(EChanneledState::Idle));
	TestEqual(TEXT("No handler ran"), Calls, 0);

	// The point stays: the owner's origin is 900 uu away, the point 300, and the channel completes.
	AActor* FarActor = nullptr;
	UInteractableComponent* NearPoint = SpawnWith<UInteractableComponent>(World, FVector(900.0, 0.0, 0.0), false, FarActor);
	NearPoint->SetPoint(AddMarker(FarActor, FVector(-600.0, 0.0, 0.0)));
	int32 NearCalls = 0;
	GiveUseOption(NearPoint, NearCalls, 1.0f);
	TestTrue(TEXT("The server channels the near point of a far actor"), StartOnServer(Server, NearPoint, Use, 1.0f) && Server->ChanneledState == EChanneledState::Channeling);
	Tick(Server, 0.6f);
	Tick(Server, 0.6f);
	TestEqual(TEXT("The channel completed"), NearCalls, 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
