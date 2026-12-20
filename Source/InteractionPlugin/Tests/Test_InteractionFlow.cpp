#include "Misc/AutomationTest.h"
#include "Components/InteractableComponent.h"
#include "Components/InteractionComponent.h"
#include "Detection/LineTraceDetection.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Tags/CGFGameplayTags.h"
#include "Types/CGFInteractionTypes.h"
#include "InteractionTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

// ---------------------------------------------------------------------------
// The interaction flow on a test world with the line-trace strategy (code review CR2, D-CR23 / FW-34): an interactor actor
// looking at a blocking cube with an interactable component detects it along its forward vector (no player controller: the
// strategy traces from the actor), TryInteractWith runs the interactable's handler and returns its result (standalone: the
// owner has authority), and a disabled or an out-of-range interactable fails. The world is the gravity test's: created and
// given a context, no play begun; collision queries work there.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionFlowLineTraceTest,
	"Interaction.Flow.LineTraceAndInteract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionFlowLineTraceTest::RunTest(const FString& Parameters)
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("The engine's cube mesh"), Cube))
	{
		return true;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("InteractionFlowTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);

	// The interactor: a plain actor facing +X with an interaction component on the line-trace strategy.
	AActor* Interactor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	USceneComponent* Root = NewObject<USceneComponent>(Interactor, TEXT("Root"));
	Interactor->SetRootComponent(Root);
	Root->RegisterComponent();
	UInteractionComponent* Interaction = NewObject<UInteractionComponent>(Interactor, TEXT("Interaction"));
	ULineTraceDetection* Strategy = NewObject<ULineTraceDetection>(Interaction);
	Interaction->DetectionStrategy = Strategy;
	Interaction->RegisterComponent();

	// The target: a blocking cube 300 uu ahead with an interactable whose one option is Use; its handler records the caller.
	auto SpawnInteractable = [World, Cube](const FVector& Location, bool bEnabled, AActor*& OutActor, UInteractableComponent*& OutComponent, TArray<AActor*>& Callers)
	{
		AStaticMeshActor* Target = World->SpawnActor<AStaticMeshActor>(Location, FRotator::ZeroRotator);
		Target->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Target->GetStaticMeshComponent()->SetStaticMesh(Cube);
		Target->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
		UInteractableComponent* Interactable = NewObject<UInteractableComponent>(Target, TEXT("Interactable"));
		Interactable->bIsEnabled = bEnabled;
		FInteractionOption Use;
		Use.InteractionType = CGFGameplayTags::Interaction_Type_Use;
		Use.DisplayText = FText::FromString(TEXT("Use"));
		Interactable->InteractionOptions.Add(Use);
		Interactable->InteractionHandler = [&Callers](AActor* Caller, FGameplayTag) { Callers.Add(Caller); return EInteractionResult::Success; };
		Interactable->RegisterComponent();
		OutActor = Target;
		OutComponent = Interactable;
	};
	TArray<AActor*> Callers;
	AActor* Target = nullptr;
	UInteractableComponent* Interactable = nullptr;
	SpawnInteractable(FVector(300.0, 0.0, 0.0), true, Target, Interactable, Callers);

	// Detection: the strategy's trace from the actor along its forward vector hits the cube.
	TArray<AActor*> Candidates;
	Strategy->DetectInteractables(Interactor, Interaction->InteractionRange, Candidates);
	TestTrue(TEXT("The line trace finds the cube ahead"), Candidates.Contains(Target));

	// The flow: the handler runs with the interactor and its result comes back.
	const EInteractionResult Used = Interaction->TryInteractWith(Target, CGFGameplayTags::Interaction_Type_Use);
	TestEqual(TEXT("Using the interactable succeeds"), static_cast<int32>(Used), static_cast<int32>(EInteractionResult::Success));
	TestEqual(TEXT("The handler ran once"), Callers.Num(), 1);
	TestTrue(TEXT("The handler saw the interactor"), Callers.Num() == 1 && Callers[0] == Interactor);

	// An option the interactable does not offer fails in the interactable; a disabled one and one out of range fail before it.
	TestEqual(TEXT("An option the interactable lacks is Failed"), static_cast<int32>(Interaction->TryInteractWith(Target, CGFGameplayTags::Interaction_Type_Pickup)),
		static_cast<int32>(EInteractionResult::Failed));
	Interactable->bIsEnabled = false;
	TestEqual(TEXT("A disabled interactable is Failed"), static_cast<int32>(Interaction->TryInteractWith(Target, CGFGameplayTags::Interaction_Type_Use)),
		static_cast<int32>(EInteractionResult::Failed));
	Interactable->bIsEnabled = true;
	AActor* Far = nullptr;
	UInteractableComponent* FarInteractable = nullptr;
	SpawnInteractable(FVector(Interaction->InteractionRange * 3.0, 0.0, 0.0), true, Far, FarInteractable, Callers);
	TestEqual(TEXT("An interactable out of range is Failed"), static_cast<int32>(Interaction->TryInteractWith(Far, CGFGameplayTags::Interaction_Type_Use)),
		static_cast<int32>(EInteractionResult::Failed));
	TestEqual(TEXT("No handler ran for the refusals"), Callers.Num(), 1);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

// ---------------------------------------------------------------------------
// An interactor's owner may refuse for itself (a seated character): the request check asks it
// (ICGFInteractionSourceInterface::IsInteractionRefused) after the point's own tests, on the server for a client's
// request (instant and held) and on the machine that asks. The answer is NotAllowed and no handler runs.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionFlowSourceRefusesTest,
	"Interaction.Flow.SourceRefuses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionFlowSourceRefusesTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionFlowSourceRefusesTest"));
	UWorld* World = Scope.World;
	// The owner is asked through its interface, an actor's event: the engine runs none in a world whose actors are not
	// initialized (AActor::ProcessEvent), and the helpers' world is one until this.
	World->InitializeActorsForPlay(FURL());
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, Target);
	int32 Calls = 0;
	GiveUseOption(Point, Calls);

	AActor* ServerPlayer = nullptr;
	UInteractionComponent* Server = SpawnInteractor(World, FVector::ZeroVector, false, ServerPlayer, 400.0f, FRotator::ZeroRotator, AInteractionTestSource::StaticClass());
	AInteractionTestSource* Source = Cast<AInteractionTestSource>(ServerPlayer);
	if (!TestNotNull(TEXT("The interactor's owner is the test source"), Source))
	{
		return true;
	}
	UInteractionEventRecorder* Events = Record(Server);

	Source->bMayInteract = false;
	TestTrue(TEXT("The instant request reached the server"), RequestOnServer(Server, Point, Use));
	TestEqual(TEXT("No handler ran for an owner that refuses"), Calls, 0);
	TestTrue(TEXT("The server answered NotAllowed"), Events->Failed.Num() == 1 && Events->Failed[0] == EInteractionResult::NotAllowed);
	TestTrue(TEXT("The held request reached the server"), StartOnServer(Server, Point, Use, 1.0f));
	TestEqual(TEXT("An owner that refuses starts no channel"), State(Server), static_cast<int32>(EChanneledState::Idle));
	TestTrue(TEXT("The server answered NotAllowed again"), Events->Failed.Num() == 2 && Events->Failed[1] == EInteractionResult::NotAllowed);
	TestEqual(TEXT("The machine that asks is refused at once (Failed, as for every refusal there)"), static_cast<int32>(Server->TryInteractWithPoint(Point, Use)), static_cast<int32>(EInteractionResult::Failed));
	TestEqual(TEXT("Still no handler ran"), Calls, 0);

	Source->bMayInteract = true;
	TestTrue(TEXT("The request reached the server"), RequestOnServer(Server, Point, Use));
	TestEqual(TEXT("An owner that allows it: the handler ran once"), Calls, 1);
	return true;
}

// An owner that refuses finds no target either: nothing is offered to a player who could not use it (a seated one).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionFlowRefusingSourceDetectsNothingTest,
	"Interaction.Flow.RefusingSourceDetectsNothing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionFlowRefusingSourceDetectsNothingTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionFlowRefusingSourceDetectsNothingTest"));
	UWorld* World = Scope.World;
	World->InitializeActorsForPlay(FURL()); // the owner is asked through its interface (SourceRefuses)

	// One actor 300 uu ahead with a colliding cube (detection finds actors by their shapes) and a point on its near side.
	AActor* Car = World->SpawnActor<AActor>(FVector(300.0, 0.0, 0.0), FRotator::ZeroRotator);
	USceneComponent* Root = NewObject<USceneComponent>(Car, TEXT("Root"));
	Car->SetRootComponent(Root);
	Root->RegisterComponent();
	Car->SetActorLocation(FVector(300.0, 0.0, 0.0));
	if (!TestNotNull(TEXT("The engine's cube mesh"), AddBlockingCube(Car, FVector::ZeroVector)))
	{
		return true;
	}
	UInteractableComponent* Point = AddComponent<UInteractableComponent>(Car, TEXT("P1"));
	Point->SetPoint(nullptr, NAME_None, FVector(-80.0, 0.0, 0.0));
	int32 Calls = 0;
	GiveUseOption(Point, Calls);

	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player, 400.0f, FRotator::ZeroRotator, AInteractionTestSource::StaticClass());
	AInteractionTestSource* Source = Cast<AInteractionTestSource>(Player);
	if (!TestNotNull(TEXT("The interactor's owner is the test source"), Source))
	{
		return true;
	}
	Interaction->RefreshDetection();
	TestTrue(TEXT("An owner that allows it finds the point"), Interaction->CurrentBestTarget.Get() == Point);
	TestEqual(TEXT("in its reach"), Interaction->NearbyInteractables.Num(), 1);

	Source->bMayInteract = false;
	Interaction->RefreshDetection();
	TestNull(TEXT("An owner that refuses has no target"), Interaction->CurrentBestTarget.Get());
	TestEqual(TEXT("and nothing in its reach"), Interaction->NearbyInteractables.Num(), 0);

	Source->bMayInteract = true;
	Interaction->RefreshDetection();
	TestTrue(TEXT("Allowing it again, the next pass finds the point"), Interaction->CurrentBestTarget.Get() == Point);
	return true;
}

// An owner that says nothing (it does not implement the interface) is allowed, as before.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionFlowSourceWithoutAnswerTest,
	"Interaction.Flow.SourceWithoutAnswer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionFlowSourceWithoutAnswerTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionFlowSourceWithoutAnswerTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, Target);
	int32 Calls = 0;
	GiveUseOption(Point, Calls);
	AActor* ServerPlayer = nullptr;
	UInteractionComponent* Server = SpawnInteractor(World, FVector::ZeroVector, false, ServerPlayer);
	TestTrue(TEXT("The request reached the server"), RequestOnServer(Server, Point, Use));
	TestEqual(TEXT("A plain actor's request runs the handler"), Calls, 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
