#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

/**
 * What the interaction tests share: a game world that has not begun play (components register, collision queries work,
 * nothing ticks unless the test ticks it), and actors with one component on a scene root.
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

	/** An actor with a scene root at Location (a client's own pawn when bRemote: role AutonomousProxy), and the component T registered on it. */
	template <typename T>
	T* SpawnWith(UWorld* World, const FVector& Location, bool bRemote, AActor*& OutActor, const FRotator& Rotation = FRotator::ZeroRotator)
	{
		AActor* Actor = World->SpawnActor<AActor>(Location, Rotation);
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
}

#endif // WITH_DEV_AUTOMATION_TESTS
