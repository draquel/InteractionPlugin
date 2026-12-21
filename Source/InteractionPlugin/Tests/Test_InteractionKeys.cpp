#include "Misc/AutomationTest.h"
#include "Components/InteractableComponent.h"
#include "Components/InteractionComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "InteractionTestHelpers.h"
#include "Tags/CGFGameplayTags.h"
#include "Testing/CGFTestGameInstance.h"
#include "Types/CGFInteractionTypes.h"
#include "UI/InteractionPromptWidget.h"

#if WITH_DEV_AUTOMATION_TESTS

// ---------------------------------------------------------------------------
// A point offers a player at most one option per interact key (the first key and the alternate one), the server runs
// only what the point offers that player, and the prompt says both. The worlds are the other interaction tests': play
// has not begun, so the test names the target itself (CurrentBestTarget) where a key needs one.
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionFlowTwoKeysTest,
	"Interaction.Flow.TwoKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionFlowTwoKeysTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionFlowTwoKeysTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;
	const FGameplayTag Pickup = CGFGameplayTags::Interaction_Type_Pickup;

	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, Target);
	AddOption(Point, Use, TEXT("Open"));
	AddOption(Point, Pickup, TEXT("Take"), /*bAlternateKey=*/true);
	TArray<FGameplayTag> Ran;
	Point->InteractionHandler = [&Ran](AActor*, FGameplayTag Type) { Ran.Add(Type); return EInteractionResult::Success; };

	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player);
	Interaction->CurrentBestTarget = Point;

	FInteractionOption Offered;
	TestTrue(TEXT("The first key's option is the unflagged one"), Interaction->GetOfferedOption(Point, false, Offered) && Offered.InteractionType == Use);
	TestTrue(TEXT("The alternate key's option is the flagged one"), Interaction->GetOfferedOption(Point, true, Offered) && Offered.InteractionType == Pickup);
	TestFalse(TEXT("No point offers nothing"), Interaction->GetOfferedOption(nullptr, false, Offered));

	TestEqual(TEXT("The first key runs the first option"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::Success));
	TestTrue(TEXT("Its handler ran with its type"), Ran.Num() == 1 && Ran[0] == Use);
	TestEqual(TEXT("The alternate key runs the alternate option"), Int(Interaction->PressInteract(true)), Int(EInteractionResult::Success));
	TestTrue(TEXT("The alternate handler ran with its type"), Ran.Num() == 2 && Ran[1] == Pickup);
	TestEqual(TEXT("A request with no type is the first key's option"), Int(Interaction->TryInteract(FGameplayTag())), Int(EInteractionResult::Success));
	TestTrue(TEXT("The first option ran"), Ran.Num() == 3 && Ran[2] == Use);

	// Only the alternate option is offered: the first key has nothing to do.
	Point->InteractionOptions.RemoveAt(0);
	TestFalse(TEXT("Nothing is offered on the first key"), Interaction->GetOfferedOption(Point, false, Offered));
	TestEqual(TEXT("The first key is Failed"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::Failed));
	TestEqual(TEXT("A request with no type is Failed too"), Int(Interaction->TryInteract(FGameplayTag())), Int(EInteractionResult::Failed));
	TestEqual(TEXT("No handler ran for either"), Ran.Num(), 3);

	// On a client the same press sends nothing: Failed, where a request that went to the server is InProgress.
	AActor* ClientPlayer = nullptr;
	UInteractionComponent* Client = SpawnInteractor(World, FVector::ZeroVector, true, ClientPlayer);
	Client->CurrentBestTarget = Point;
	TestEqual(TEXT("A client's first key with nothing on it sends nothing"), Int(Client->PressInteract(false)), Int(EInteractionResult::Failed));
	TestEqual(TEXT("A client's request with no type sends nothing"), Int(Client->TryInteract(FGameplayTag())), Int(EInteractionResult::Failed));
	TestEqual(TEXT("A client's alternate key goes to the server"), Int(Client->PressInteract(true)), Int(EInteractionResult::InProgress));
	Client->CurrentBestTarget = nullptr;
	TestEqual(TEXT("A key with no target is Failed"), Int(Client->PressInteract(true)), Int(EInteractionResult::Failed));
	TestEqual(TEXT("No handler ran on the client"), Ran.Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionFlowOfferedPerPlayerTest,
	"Interaction.Flow.OfferedPerPlayer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionFlowOfferedPerPlayerTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionFlowOfferedPerPlayerTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;
	const FGameplayTag Pickup = CGFGameplayTags::Interaction_Type_Pickup;

	AActor* FirstPlayer = nullptr;
	AActor* SecondPlayer = nullptr;
	UInteractionComponent* First = SpawnInteractor(World, FVector::ZeroVector, false, FirstPlayer);
	UInteractionComponent* Second = SpawnInteractor(World, FVector(0.0, 50.0, 0.0), false, SecondPlayer);
	UInteractionEventRecorder* FirstEvents = Record(First);
	UInteractionEventRecorder* SecondEvents = Record(Second);

	// The fixed list has Use and Pickup. The point offers Use to the first player and nothing to the second; Pickup to nobody.
	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, Target);
	AddOption(Point, Use, TEXT("Open"));
	AddOption(Point, Pickup, TEXT("Take"));
	TArray<AActor*> Callers;
	Point->InteractionHandler = [&Callers](AActor* Caller, FGameplayTag) { Callers.Add(Caller); return EInteractionResult::Success; };
	Point->OptionsModifier = [SecondPlayer](AActor* Interactor, TArray<FInteractionOption>& InOutOptions)
	{
		InOutOptions.RemoveAll([Interactor, SecondPlayer](const FInteractionOption& Option)
		{
			return Interactor == SecondPlayer || Option.InteractionType == CGFGameplayTags::Interaction_Type_Pickup;
		});
	};

	TestTrue(TEXT("The first player's request reached the server"), RequestOnServer(First, Point, Use));
	TestTrue(TEXT("The server ran it for the first player"), Callers.Num() == 1 && Callers[0] == FirstPlayer);
	TestTrue(TEXT("The first player was answered Success"), FirstEvents->Completed.Num() == 1 && FirstEvents->Completed[0] == EInteractionResult::Success);

	TestTrue(TEXT("The second player's request reached the server"), RequestOnServer(Second, Point, Use));
	TestEqual(TEXT("The server ran nothing for a player the point offers nothing"), Callers.Num(), 1);
	TestTrue(TEXT("The second player was answered Failed"), SecondEvents->Failed.Num() == 1 && SecondEvents->Failed[0] == EInteractionResult::Failed);
	TestTrue(TEXT("The answer names the type that was asked"), SecondEvents->FailedTypes.Num() == 1 && SecondEvents->FailedTypes[0] == Use);

	TestTrue(TEXT("A request for a type in the fixed list that is not offered reached the server"), RequestOnServer(First, Point, Pickup));
	TestEqual(TEXT("It ran nothing"), Callers.Num(), 1);
	TestTrue(TEXT("It was answered Failed"), FirstEvents->Failed.Num() == 1 && FirstEvents->Failed[0] == EInteractionResult::Failed
		&& FirstEvents->FailedTypes[0] == Pickup);

	// A hold is the same: what the point does not offer this player starts no channel.
	Point->InteractionOptions[0].bRequiresHold = true;
	Point->InteractionOptions[0].HoldDuration = 1.0f;
	StartOnServer(Second, Point, Use, 1.0f);
	TestEqual(TEXT("A hold the point does not offer the player starts no channel"), State(Second), static_cast<int32>(EChanneledState::Idle));
	StartOnServer(First, Point, Use, 1.0f);
	TestEqual(TEXT("The same hold starts for the player it is offered to"), State(First), static_cast<int32>(EChanneledState::Channeling));

	// The point itself answers the same way, for code that calls it directly.
	TestEqual(TEXT("Interact for a player with no option is Failed"), Int(Point->Interact(SecondPlayer, Use)), Int(EInteractionResult::Failed));
	TestEqual(TEXT("Interact with no type for a player with no option is Failed"), Int(Point->Interact(SecondPlayer, FGameplayTag())), Int(EInteractionResult::Failed));
	TestEqual(TEXT("No handler ran for them"), Callers.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionFlowOneOptionUnchangedTest,
	"Interaction.Flow.OneOptionUnchanged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionFlowOneOptionUnchangedTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionFlowOneOptionUnchangedTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;

	// The single-option flow (Interaction.Flow.LineTraceAndInteract), asked through the key: one Use option, no flags.
	AActor* Target = nullptr;
	UInteractableComponent* Point = SpawnWith<UInteractableComponent>(World, FVector(300.0, 0.0, 0.0), false, Target);
	AddOption(Point, Use, TEXT("Use"));
	TArray<AActor*> Callers;
	Point->InteractionHandler = [&Callers](AActor* Caller, FGameplayTag) { Callers.Add(Caller); return EInteractionResult::Success; };

	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player, 1000.0f);
	Interaction->CurrentBestTarget = Point;

	TestEqual(TEXT("The key uses the interactable"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::Success));
	TestEqual(TEXT("The handler ran once"), Callers.Num(), 1);
	TestTrue(TEXT("The handler saw the interactor"), Callers.Num() == 1 && Callers[0] == Player);
	TestEqual(TEXT("It is no hold: nothing channels"), State(Interaction), static_cast<int32>(EChanneledState::Idle));
	Interaction->ReleaseInteract(false);
	TestEqual(TEXT("Letting the key go changes nothing"), Callers.Num(), 1);
	TestEqual(TEXT("The alternate key has nothing to do"), Int(Interaction->PressInteract(true)), Int(EInteractionResult::Failed));

	TestEqual(TEXT("An option the interactable lacks is Failed"), Int(Interaction->TryInteractWith(Target, CGFGameplayTags::Interaction_Type_Pickup)),
		Int(EInteractionResult::Failed));
	Point->bIsEnabled = false;
	TestEqual(TEXT("A disabled interactable is Failed"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::Failed));
	Point->bIsEnabled = true;
	Player->SetActorLocation(FVector(-Interaction->InteractionRange * 2.0, 0.0, 0.0));
	TestEqual(TEXT("An interactable out of range is Failed"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::Failed));
	Player->SetActorLocation(FVector::ZeroVector);
	Interaction->CurrentBestTarget = nullptr;
	TestEqual(TEXT("No target is Failed"), Int(Interaction->PressInteract(false)), Int(EInteractionResult::Failed));
	TestEqual(TEXT("No handler ran for the refusals"), Callers.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPromptLinesTest,
	"Interaction.Prompt.Lines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPromptLinesTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionPromptLinesTest"));
	UWorld* World = Scope.World;
	const FGameplayTag Use = CGFGameplayTags::Interaction_Type_Use;
	const FGameplayTag Pickup = CGFGameplayTags::Interaction_Type_Pickup;

	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player);
	UInteractionEventRecorder* Events = Record(Interaction);

	auto Rows = [Player](const UInteractableComponent* Point, FText& OutStatus)
	{
		TArray<FText> Lines;
		UInteractionPromptWidget::BuildLines(Point, Player, OutStatus, Lines);
		TArray<FString> Strings;
		for (const FText& Line : Lines)
		{
			Strings.Add(Line.ToString());
		}
		return Strings;
	};
	FText Status;

	// One unflagged option and no status: one row, the key and the action.
	AActor* DoorActor = nullptr;
	UInteractableComponent* Door = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, DoorActor);
	AddOption(Door, Use, TEXT("Open"));
	TArray<FString> DoorRows = Rows(Door, Status);
	TestTrue(TEXT("A point with no status text has none"), Status.IsEmpty());
	TestTrue(TEXT("One press option is one row"), DoorRows.Num() == 1 && DoorRows[0] == TEXT("[E]  Open"));

	// A status and an option on each key, listed alternate first: the status, then the rows in key order.
	AActor* CapActor = nullptr;
	UInteractableComponent* Cap = SpawnWith<UInteractableComponent>(World, FVector(100.0, 100.0, 0.0), false, CapActor);
	AddOption(Cap, Pickup, TEXT("Siphon"), /*bAlternateKey=*/true, 1.0f, true);
	AddOption(Cap, Use, TEXT("Pour"), false, 1.0f, true);
	AddOption(Cap, CGFGameplayTags::Interaction_Type_Open, TEXT("Never shown"), false);
	Cap->SetStatusText(FText::FromString(TEXT("Fuel  12 of 55 L")));
	TArray<FString> CapRows = Rows(Cap, Status);
	TestEqual(TEXT("The status line is the point's"), Status.ToString(), FString(TEXT("Fuel  12 of 55 L")));
	TestEqual(TEXT("The point's status reads back"), Cap->GetStatusText().ToString(), FString(TEXT("Fuel  12 of 55 L")));
	TestEqual(TEXT("One row per offered key"), CapRows.Num(), 2);
	TestTrue(TEXT("The first key's row is first, and says it is held"), CapRows.Num() == 2 && CapRows[0] == TEXT("[E] hold  Pour"));
	TestTrue(TEXT("The alternate key's row is second"), CapRows.Num() == 2 && CapRows[1] == TEXT("[G] hold  Siphon"));

	// An option with no text reads "Interact"; nothing offered is no row, the status still there.
	Cap->InteractionOptions[1].DisplayText = FText::GetEmpty();
	CapRows = Rows(Cap, Status);
	TestTrue(TEXT("An option with no text reads Interact"), CapRows.Num() == 2 && CapRows[0] == TEXT("[E] hold  Interact"));
	Cap->OptionsModifier = [](AActor*, TArray<FInteractionOption>& InOutOptions) { InOutOptions.Reset(); };
	CapRows = Rows(Cap, Status);
	TestTrue(TEXT("Nothing offered is no row, and the status stays"), CapRows.Num() == 0 && !Status.IsEmpty());
	TArray<FText> None;
	UInteractionPromptWidget::BuildLines(nullptr, Player, Status, None);
	TestTrue(TEXT("No point is no status and no row"), Status.IsEmpty() && None.Num() == 0);
	Cap->OptionsModifier = nullptr;

	// A change of the status text tells the interactor that has the point as its target (its prompt rebuilds); the same
	// text again tells nobody. Detection finds actors by their shapes, so the door gets one.
	if (!TestNotNull(TEXT("The engine's cube mesh"), AddBlockingCube(DoorActor, FVector::ZeroVector)))
	{
		return true;
	}
	Interaction->RefreshDetection();
	UInteractableComponent* Chosen = Interaction->CurrentBestTarget.Get();
	if (!TestNotNull(TEXT("Detection chose a target"), Chosen))
	{
		return true;
	}
	const int32 FoundBefore = Events->Found.Num();
	Chosen->SetStatusText(FText::FromString(TEXT("Fuel  13 of 55 L")));
	TestEqual(TEXT("A new status text re-announces the target"), Events->Found.Num(), FoundBefore + 1);
	Chosen->SetStatusText(FText::FromString(TEXT("Fuel  13 of 55 L")));
	TestEqual(TEXT("The same text again does not"), Events->Found.Num(), FoundBefore + 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionPromptStatusForInteractorTest,
	"Interaction.Prompt.StatusForInteractor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionPromptStatusForInteractorTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionPromptStatusForInteractorTest"));
	UWorld* World = Scope.World;

	AActor* WithCan = nullptr;
	AActor* WithoutCan = nullptr;
	SpawnInteractor(World, FVector::ZeroVector, false, WithCan);
	SpawnInteractor(World, FVector(0.0, 100.0, 0.0), false, WithoutCan);
	AActor* CapActor = nullptr;
	UInteractableComponent* Cap = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, CapActor);
	AddOption(Cap, CGFGameplayTags::Interaction_Type_Use, TEXT("Pour"), false, 1.0f, true);

	auto StatusFor = [Cap](AActor* Interactor)
	{
		FText Status;
		TArray<FText> Lines;
		UInteractionPromptWidget::BuildLines(Cap, Interactor, Status, Lines);
		return Status.ToString();
	};

	// With no modifier every interactor reads the point's own line.
	Cap->SetStatusText(FText::FromString(TEXT("Fuel cap  31 / 50 L")));
	TestEqual(TEXT("With no modifier the line for an interactor is the point's"), Cap->GetStatusTextFor(WithCan).ToString(), FString(TEXT("Fuel cap  31 / 50 L")));
	TestEqual(TEXT("and the prompt shows it"), StatusFor(WithoutCan), FString(TEXT("Fuel cap  31 / 50 L")));

	// A modifier says more to the one it concerns.
	Cap->StatusModifier = [WithoutCan](AActor* Interactor, FText& InOutStatus)
	{
		if (Interactor == WithoutCan)
		{
			InOutStatus = FText::FromString(InOutStatus.ToString() + TEXT("  needs a fuel can"));
		}
	};
	TestEqual(TEXT("The interactor the modifier leaves alone reads the point's line"), StatusFor(WithCan), FString(TEXT("Fuel cap  31 / 50 L")));
	TestEqual(TEXT("The other reads what the modifier made of it"), StatusFor(WithoutCan), FString(TEXT("Fuel cap  31 / 50 L  needs a fuel can")));
	TestEqual(TEXT("The point's own line is unchanged"), Cap->GetStatusText().ToString(), FString(TEXT("Fuel cap  31 / 50 L")));
	TestEqual(TEXT("Nobody asking reads the point's line as the modifier leaves it for nobody"), Cap->GetStatusTextFor(nullptr).ToString(), FString(TEXT("Fuel cap  31 / 50 L")));

	// A point with no line of its own can be given one for an interactor.
	Cap->SetStatusText(FText::GetEmpty());
	Cap->StatusModifier = [WithoutCan](AActor* Interactor, FText& InOutStatus)
	{
		if (Interactor == WithoutCan)
		{
			InOutStatus = FText::FromString(TEXT("needs a fuel can"));
		}
	};
	TestTrue(TEXT("No line for the one"), StatusFor(WithCan).IsEmpty());
	TestEqual(TEXT("and a line for the other"), StatusFor(WithoutCan), FString(TEXT("needs a fuel can")));
	Cap->StatusModifier = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionTargetingOfferChangeReannouncesTest,
	"Interaction.Targeting.OfferChangeReannounces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionTargetingOfferChangeReannouncesTest::RunTest(const FString& Parameters)
{
	using namespace InteractionTestHelpers;
	FWorldScope Scope(TEXT("InteractionTargetingOfferChangeReannouncesTest"));
	UWorld* World = Scope.World;

	AActor* Player = nullptr;
	UInteractionComponent* Interaction = SpawnInteractor(World, FVector::ZeroVector, false, Player);
	UInteractionEventRecorder* Events = Record(Interaction);

	// What the point offers depends on what the interactor carries, which the point is never told about.
	AActor* CapActor = nullptr;
	UInteractableComponent* Cap = SpawnWith<UInteractableComponent>(World, FVector(100.0, 0.0, 0.0), false, CapActor);
	AddOption(Cap, CGFGameplayTags::Interaction_Type_Use, TEXT("Pour"), false, 1.0f, true);
	int32 CarriedLitres = 12;
	Cap->OptionsModifier = [&CarriedLitres](AActor*, TArray<FInteractionOption>& InOutOptions)
	{
		if (CarriedLitres <= 0)
		{
			InOutOptions.Reset();
		}
		else if (InOutOptions.Num() > 0)
		{
			InOutOptions[0].DisplayText = FText::FromString(FString::Printf(TEXT("Pour from can (%d L)"), CarriedLitres));
		}
	};
	bool bNeedsCan = false;
	Cap->StatusModifier = [&bNeedsCan](AActor*, FText& InOutStatus)
	{
		if (bNeedsCan)
		{
			InOutStatus = FText::FromString(TEXT("needs a fuel can"));
		}
	};
	if (!TestNotNull(TEXT("The engine's cube mesh"), AddBlockingCube(CapActor, FVector::ZeroVector)))
	{
		return true;
	}

	Interaction->RefreshDetection();
	if (!TestTrue(TEXT("Detection chose the cap"), Interaction->CurrentBestTarget.Get() == Cap))
	{
		return true;
	}
	const int32 Found = Events->Found.Num();
	Interaction->RefreshDetection();
	Interaction->RefreshDetection();
	TestEqual(TEXT("The same target offering the same is not announced again"), Events->Found.Num(), Found);

	CarriedLitres = 10;
	Interaction->RefreshDetection();
	TestEqual(TEXT("A changed option text announces the target again, so the prompt is rebuilt"), Events->Found.Num(), Found + 1);
	Interaction->RefreshDetection();
	TestEqual(TEXT("once"), Events->Found.Num(), Found + 1);

	CarriedLitres = 0;
	Interaction->RefreshDetection();
	TestEqual(TEXT("An option that is no longer offered announces it again"), Events->Found.Num(), Found + 2);

	bNeedsCan = true;
	Interaction->RefreshDetection();
	TestEqual(TEXT("A changed status for this interactor announces it again"), Events->Found.Num(), Found + 3);
	Interaction->RefreshDetection();
	TestEqual(TEXT("and once"), Events->Found.Num(), Found + 3);

	// The point's own notice is not doubled by the next pass.
	CarriedLitres = 5;
	Cap->NotifyOptionsChanged();
	TestEqual(TEXT("The point's own notice announces it"), Events->Found.Num(), Found + 4);
	Interaction->RefreshDetection();
	TestEqual(TEXT("and the pass after it does not announce the same change again"), Events->Found.Num(), Found + 4);
	TestEqual(TEXT("The target was never lost"), Events->Lost.Num(), 0);
	Cap->OptionsModifier = nullptr;
	Cap->StatusModifier = nullptr;
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
