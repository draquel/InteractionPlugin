#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InteractableComponent.h"
#include "Components/InteractionComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Detection/SphereOverlapDetection.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Tags/CGFGameplayTags.h"
#include "Testing/CGFTestGameInstance.h"
#include "Testing/InteractionEventRecorder.h"
#include "Testing/InteractionTestSource.h"
#include "Types/CGFInteractionTypes.h"

/**
 * What the interaction tests share: a game world that has not begun play (components register, collision queries work,
 * nothing ticks unless the test ticks it), actors with one component on a scene root, and a simulated server and client
 * in that one world: the server's interactor has authority, the client's is an actor with role AutonomousProxy. The
 * client's Server RPCs are absorbed (the world is standalone), so a test delivers them to the server's component with
 * CGFTesting::FRPCCall, and the server's answer (ClientRPC_InteractionResult) to the client's the same way.
 */
namespace InteractionTestHelpers
{
	/** A created game world with a context, destroyed with the scope. */
	struct FWorldScope
	{
		UWorld* World = nullptr;
		explicit FWorldScope(const TCHAR* Name)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, Name);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		}
		~FWorldScope()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
	};

	/** An actor (of ActorClass) with a scene root at Location (a client's own pawn when bRemote: role AutonomousProxy), and the component T registered on it. */
	template <typename T>
	T* SpawnWith(UWorld* World, const FVector& Location, bool bRemote, AActor*& OutActor, const FRotator& Rotation = FRotator::ZeroRotator,
		UClass* ActorClass = AActor::StaticClass())
	{
		AActor* Actor = World->SpawnActor<AActor>(ActorClass, Location, Rotation);
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorLocationAndRotation(Location, Rotation);
		if (bRemote)
		{
			Actor->SetRole(ROLE_AutonomousProxy);
		}
		T* Component = NewObject<T>(Actor);
		Component->RegisterComponent();
		OutActor = Actor;
		return Component;
	}

	/** One more component of type T on Actor, registered. */
	template <typename T>
	T* AddComponent(AActor* Actor, FName Name)
	{
		T* Component = NewObject<T>(Actor, Name);
		Component->RegisterComponent();
		return Component;
	}

	/** A scene component attached to Actor's root at RelativeLocation, registered. */
	inline USceneComponent* AddMarker(AActor* Actor, const FVector& RelativeLocation, FName Name = TEXT("Marker"))
	{
		USceneComponent* Marker = NewObject<USceneComponent>(Actor, Name);
		Marker->SetupAttachment(Actor->GetRootComponent());
		Marker->SetRelativeLocation(RelativeLocation);
		Marker->RegisterComponent();
		return Marker;
	}

	/** The engine's 100 uu cube attached to Actor's root at RelativeLocation, blocking every channel. @return Null when the mesh is missing */
	inline UStaticMeshComponent* AddBlockingCube(AActor* Actor, const FVector& RelativeLocation, const FVector& Scale = FVector::OneVector, FName Name = TEXT("Cube"))
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube)
		{
			return nullptr;
		}
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor, Name);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetupAttachment(Actor->GetRootComponent());
		Mesh->SetRelativeLocation(RelativeLocation);
		Mesh->SetRelativeScale3D(Scale);
		Mesh->SetStaticMesh(Cube);
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		Mesh->RegisterComponent();
		return Mesh;
	}

	/** An interactor: an actor at Location facing Rotation with an interaction component of the given range on the sphere strategy. */
	inline UInteractionComponent* SpawnInteractor(UWorld* World, const FVector& Location, bool bRemote, AActor*& OutActor,
		float Range = 400.0f, const FRotator& Rotation = FRotator::ZeroRotator, UClass* ActorClass = AActor::StaticClass())
	{
		UInteractionComponent* Interaction = SpawnWith<UInteractionComponent>(World, Location, bRemote, OutActor, Rotation, ActorClass);
		Interaction->InteractionRange = Range;
		Interaction->DetectionStrategy = NewObject<USphereOverlapDetection>(Interaction);
		return Interaction;
	}

	/** Give Point one Use option whose handler counts its calls in Calls (which must outlive the point). */
	inline void GiveUseOption(UInteractableComponent* Point, int32& Calls, float HoldSeconds = 0.0f)
	{
		FInteractionOption Use;
		Use.InteractionType = CGFGameplayTags::Interaction_Type_Use;
		Use.DisplayText = FText::FromString(TEXT("Use"));
		Use.bRequiresHold = HoldSeconds > 0.0f;
		Use.HoldDuration = HoldSeconds;
		Point->InteractionOptions.Add(Use);
		Point->InteractionHandler = [&Calls](AActor*, FGameplayTag) { ++Calls; return EInteractionResult::Success; };
	}

	/**
	 * One more option on Point.
	 * @param HoldSeconds Over 0: a hold of that length
	 * @return The option as added
	 */
	inline FInteractionOption AddOption(UInteractableComponent* Point, FGameplayTag Type, const TCHAR* Text, bool bAlternateKey = false,
		float HoldSeconds = 0.0f, bool bRepeat = false)
	{
		FInteractionOption Option;
		Option.InteractionType = Type;
		Option.DisplayText = FText::FromString(Text);
		Option.bAlternateKey = bAlternateKey;
		Option.bRequiresHold = HoldSeconds > 0.0f;
		Option.HoldDuration = HoldSeconds;
		Option.bRepeatWhileHeld = bRepeat;
		Point->InteractionOptions.Add(Option);
		return Option;
	}

	inline int32 Int(EInteractionResult Result)
	{
		return static_cast<int32>(Result);
	}

	/** An event recorder listening to Source. */
	inline UInteractionEventRecorder* Record(UInteractionComponent* Source)
	{
		UInteractionEventRecorder* Recorder = NewObject<UInteractionEventRecorder>(Source);
		Recorder->Listen(Source);
		return Recorder;
	}

	inline void Tick(UInteractionComponent* Component, float Seconds)
	{
		static_cast<UActorComponent*>(Component)->TickComponent(Seconds, LEVELTICK_All, nullptr);
	}

	/** Deliver the client's instant request to the server's component. */
	inline bool RequestOnServer(UInteractionComponent* Server, UInteractableComponent* Point, FGameplayTag Type)
	{
		return CGFTesting::FRPCCall(Server, TEXT("ServerRPC_RequestInteract"))
			.Set(TEXT("Point"), Point).Set(TEXT("InteractionType"), Type).Send();
	}

	/** Deliver the client's channel start to the server's component. */
	inline bool StartOnServer(UInteractionComponent* Server, UInteractableComponent* Point, FGameplayTag Type, float Duration)
	{
		return CGFTesting::FRPCCall(Server, TEXT("ServerRPC_StartChanneledInteraction"))
			.Set(TEXT("Point"), Point).Set(TEXT("InteractionType"), Type).Set(TEXT("Duration"), Duration).Send();
	}

	/** Deliver the server's answer to the client's component. */
	inline bool AnswerClient(UInteractionComponent* Client, UInteractableComponent* Point, FGameplayTag Type, EInteractionResult Result)
	{
		return CGFTesting::FRPCCall(Client, TEXT("ClientRPC_InteractionResult"))
			.Set(TEXT("Point"), Point).Set(TEXT("InteractionType"), Type).Set(TEXT("Result"), Result).Send();
	}

	inline int32 State(const UInteractionComponent* Component)
	{
		return static_cast<int32>(Component->ChanneledState);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
