#include "Misc/AutomationTest.h"
#include "Components/InteractableComponent.h"
#include "Components/InteractionComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "InteractionTestHelpers.h"
#include "Tags/CGFGameplayTags.h"
#include "Testing/CGFTestGameInstance.h"
#include "Types/CGFInteractionTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

// ---------------------------------------------------------------------------
// A hold from a key: the press starts a hold option's channel, letting the key go ends it, and an option that repeats
// starts again each time it completes for as long as the key is down and the target is the point it was pressed on.
// The worlds are the channel tests' (Test_InteractionChanneled.cpp): the test ticks each component itself and names the
// target (CurrentBestTarget), since play has not begun and detection never runs.
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionChanneledPressAndReleaseTest,
	"Interaction.Channeled.PressAndRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionChanneledPressAndReleaseTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionChanneledPressAndReleaseTest"));
	UWorld* World = Scope.World;

	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, Target);
	int32 Calls = 0;
	GiveUseOption(Point, Calls, 1.0f);

	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player);
	UInteractionEventRecorder* Events = Record(Interaction);
	Interaction->CurrentBestTarget = Point;

	// Pressed and let go half way: cancelled, the handler never called.
	TestEqual(TEXT("The press starts the hold"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::InProgress));
	TestEqual(TEXT("It channels"), State(Interaction), static_cast<int32>(EChanneledState::Channeling));
	Tick(Interaction, 0.5f);
	TestEqual(TEXT("Half way the handler has not run"), Calls, 0);
	Interaction->ReleaseInteract(true);
	TestEqual(TEXT("Letting the other key go does not end it"), State(Interaction), static_cast<int32>(EChanneledState::Channeling));
	Interaction->ReleaseInteract(false);
	TestEqual(TEXT("Letting the key go ends the hold"), State(Interaction), static_cast<int32>(EChanneledState::Idle));
	TestTrue(TEXT("It was reported cancelled"), Events->Failed.Num() == 1 && Events->Failed[0] == EInteractionResult::Cancelled);
	Tick(Interaction, 1.0f);
	TestEqual(TEXT("The handler was never called"), Calls, 0);

	// Held past its time: the handler runs once, and a hold that does not repeat is over however long the key stays down.
	TestEqual(TEXT("A second press starts it again"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::InProgress));
	Tick(Interaction, 0.6f);
	Tick(Interaction, 0.5f);
	TestEqual(TEXT("Held 1.1 s, the handler ran once"), Calls, 1);
	TestEqual(TEXT("And the hold is over"), State(Interaction), static_cast<int32>(EChanneledState::Idle));
	Tick(Interaction, 3.0f);
	TestEqual(TEXT("Still once with the key down 3 s more"), Calls, 1);
	Interaction->ReleaseInteract(false);
	TestEqual(TEXT("Letting go after it finished reports nothing more"), Events->Failed.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionChanneledRepeatsTest,
	"Interaction.Channeled.Repeats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionChanneledRepeatsTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionChanneledRepeatsTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, Target);
	AddOption(Point, Use, TEXT("Pour"), false, 1.0f, /*bRepeat=*/true);
	int32 Calls = 0;
	int32 FailFrom = MAX_int32;
	Point->InteractionHandler = [&Calls, &FailFrom](AActor*, FGameplayTag)
	{
		++Calls;
		return Calls >= FailFrom ? EInteractionResult::Failed : EInteractionResult::Success;
	};

	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player);
	UInteractionEventRecorder* Events = Record(Interaction);
	Interaction->CurrentBestTarget = Point;
	auto Hold = [Interaction](int32 HalfSeconds)
	{
		for (int32 Step = 0; Step < HalfSeconds; ++Step)
		{
			Tick(Interaction, 0.5f);
		}
	};

	// Held 3.5 s: three whole holds, the fourth under way.
	TestEqual(TEXT("The press starts the hold"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::InProgress));
	Hold(7);
	TestEqual(TEXT("Held 3.5 s, the handler ran 3 times"), Calls, 3);
	TestEqual(TEXT("The fourth hold is under way"), State(Interaction), static_cast<int32>(EChanneledState::Channeling));
	TestEqual(TEXT("Each hold was announced"), Events->Started, 4);
	Interaction->ReleaseInteract(false);
	TestEqual(TEXT("Letting go ends it"), State(Interaction), static_cast<int32>(EChanneledState::Idle));
	Hold(4);
	TestEqual(TEXT("Nothing more runs"), Calls, 3);

	// A handler that answers anything but Success ends it.
	Calls = 0;
	FailFrom = 2;
	Interaction->PressInteract(false);
	Hold(7);
	TestEqual(TEXT("The handler that failed on its second call was called twice"), Calls, 2);
	TestEqual(TEXT("And the hold is over with the key still down"), State(Interaction), static_cast<int32>(EChanneledState::Idle));
	Interaction->ReleaseInteract(false);

	// The point stops offering the option (a full tank): no other hold starts.
	Calls = 0;
	FailFrom = MAX_int32;
	Point->OptionsModifier = [&Calls](AActor*, TArray<FInteractionOption>& InOutOptions)
	{
		if (Calls >= 2)
		{
			InOutOptions.Reset();
		}
	};
	Interaction->PressInteract(false);
	Hold(7);
	TestEqual(TEXT("An option withdrawn after two holds ran twice"), Calls, 2);
	TestEqual(TEXT("And nothing channels"), State(Interaction), static_cast<int32>(EChanneledState::Idle));
	Interaction->ReleaseInteract(false);
	Point->OptionsModifier = nullptr;

	// Without the flag the option runs once however long the key is held.
	Calls = 0;
	Point->InteractionOptions[0].bRepeatWhileHeld = false;
	Interaction->PressInteract(false);
	Hold(7);
	TestEqual(TEXT("An option that does not repeat ran once in 3.5 s"), Calls, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionChanneledRepeatStaysOnItsPointTest,
	"Interaction.Channeled.RepeatStaysOnItsPoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionChanneledRepeatStaysOnItsPointTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionChanneledRepeatStaysTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	// Two points with the same repeating hold.
	AActor* FirstActor = nullptr;
	AActor* SecondActor = nullptr;
	UInteractableComponent* FirstPoint = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, FirstActor);
	UInteractableComponent* SecondPoint = SpawnWith<UInteractableComponent>(World, FVector(100.0, 60.0, 0.0), false, SecondActor);
	int32 FirstCalls = 0;
	int32 SecondCalls = 0;
	AddOption(FirstPoint, Use, TEXT("Pour"), false, 1.0f, true);
	AddOption(SecondPoint, Use, TEXT("Pour"), false, 1.0f, true);
	FirstPoint->InteractionHandler = [&FirstCalls](AActor*, FGameplayTag) { ++FirstCalls; return EInteractionResult::Success; };
	SecondPoint->InteractionHandler = [&SecondCalls](AActor*, FGameplayTag) { ++SecondCalls; return EInteractionResult::Success; };

	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player);
	Interaction->CurrentBestTarget = FirstPoint;

	// The key goes down on the first point; half way through the hold the target becomes the second.
	TestEqual(TEXT("The press starts the hold on the first point"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::InProgress));
	Tick(Interaction, 0.5f);
	Interaction->CurrentBestTarget = SecondPoint;
	Tick(Interaction, 0.5f);
	TestEqual(TEXT("The hold under way completes on its own point"), FirstCalls, 1);
	TestEqual(TEXT("No hold starts on the new target"), State(Interaction), static_cast<int32>(EChanneledState::Idle));
	Tick(Interaction, 0.5f);
	Tick(Interaction, 0.5f);
	Tick(Interaction, 0.5f);
	TestEqual(TEXT("The second point's handler is never called with the key still down"), SecondCalls, 0);
	TestEqual(TEXT("Nor the first's again"), FirstCalls, 1);

	// The target comes back to the first point: still nothing until the key is pressed again.
	Interaction->CurrentBestTarget = FirstPoint;
	Tick(Interaction, 0.5f);
	Tick(Interaction, 0.5f);
	TestEqual(TEXT("Coming back to the first point starts nothing"), FirstCalls, 1);

	Interaction->ReleaseInteract(false);
	Interaction->CurrentBestTarget = SecondPoint;
	TestEqual(TEXT("A new press starts a hold on the second point"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::InProgress));
	Tick(Interaction, 0.5f);
	Tick(Interaction, 0.5f);
	TestEqual(TEXT("Its handler runs"), SecondCalls, 1);
	TestEqual(TEXT("And the hold repeats there"), State(Interaction), static_cast<int32>(EChanneledState::Channeling));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionChanneledReleaseWhileWaitingTest,
	"Interaction.Channeled.ReleaseWhileWaiting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionChanneledReleaseWhileWaitingTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionChanneledReleaseWhileWaitingTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, Target);
	AddOption(Point, Use, TEXT("Pour"), false, 1.0f, true);
	int32 Calls = 0;
	Point->InteractionHandler = [&Calls](AActor*, FGameplayTag) { ++Calls; return EInteractionResult::Success; };

	AActor* ServerPlayer = nullptr;
	AActor* ClientPlayer = nullptr;
	UInteractionComponent* Server = SpawnWith<UInteractionComponent>(World, FVector::ZeroVector, false, ServerPlayer);
	UInteractionComponent* Client = SpawnWith<UInteractionComponent>(World, FVector::ZeroVector, true, ClientPlayer);
	UInteractionEventRecorder* Events = Record(Client);
	Client->CurrentBestTarget = Point;

	// With the key down, the server's answer starts the next hold on the client, which asks the server again.
	TestEqual(TEXT("The client's press starts its hold"), Int(Client->PressInteract(false)), Int(EInteractionResult::InProgress));
	TestTrue(TEXT("The request reached the server"), StartOnServer(Server, Point, Use, 1.0f));
	Tick(Client, 1.1f);
	Tick(Server, 1.1f);
	TestEqual(TEXT("The server ran the handler"), Calls, 1);
	TestEqual(TEXT("The server is idle"), State(Server), static_cast<int32>(EChanneledState::Idle));
	TestTrue(TEXT("The answer reached the client"), AnswerClient(Client, Point, Use, EInteractionResult::Success));
	TestEqual(TEXT("With the key down the client holds again"), State(Client), static_cast<int32>(EChanneledState::Channeling));
	TestEqual(TEXT("From the start"), Client->ChanneledProgress, 0.0f);
	TestEqual(TEXT("Two holds were announced"), Events->Started, 2);

	// The second hold: the client's bar is full, the key is let go, then the server's answer comes.
	TestTrue(TEXT("The second request reached the server"), StartOnServer(Server, Point, Use, 1.0f));
	Tick(Client, 1.1f);
	TestEqual(TEXT("The client's bar is full"), Client->ChanneledProgress, 1.0f);
	Client->ReleaseInteract(false);
	TestEqual(TEXT("Letting go at a full bar does not cancel what the server is finishing"), State(Client), static_cast<int32>(EChanneledState::Channeling));
	TestEqual(TEXT("Nothing was reported cancelled"), Events->Failed.Num(), 0);
	Tick(Server, 1.1f);
	TestEqual(TEXT("The server ran the handler a second time"), Calls, 2);
	TestTrue(TEXT("The second answer reached the client"), AnswerClient(Client, Point, Use, EInteractionResult::Success));
	TestEqual(TEXT("No third hold starts"), State(Client), static_cast<int32>(EChanneledState::Idle));
	TestEqual(TEXT("Still two holds announced"), Events->Started, 2);
	TestEqual(TEXT("Both completed"), Events->Completed.Num(), 2);

	// A refusal from the server with the key down ends it too.
	Client->PressInteract(false);
	AnswerClient(Client, Point, Use, EInteractionResult::NotAllowed);
	TestEqual(TEXT("A refusal ends the hold with the key down"), State(Client), static_cast<int32>(EChanneledState::Idle));
	AnswerClient(Client, Point, Use, EInteractionResult::Success);
	TestEqual(TEXT("And a late answer starts nothing"), State(Client), static_cast<int32>(EChanneledState::Idle));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
