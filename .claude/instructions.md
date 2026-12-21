# InteractionPlugin — Plugin Instructions

> State as of 2026-12-20 (interaction points and aim-first targeting, D296; before it, code review CR5).

## Purpose

World interaction: detecting what the player can interact with, running instant and channeled interactions
server-authoritatively, representing items in the world (`AWorldItem`) and pooling those actors. Depends on
CommonGameFramework and, privately, on ItemInventoryPlugin: `AWorldItem` uses `UItemDefinition`,
`UItemFragment_WorldDisplay`, `UItemDatabaseSubsystem` and `UInventoryComponent`. That dependency is downward and
required (the `.uplugin` lists ItemInventoryPlugin; D-CR22). The plugin never references EquipmentPlugin, and nothing in
the framework depends on it.

## Reading Order

1. `Documentation/INTERACTION_SYSTEM.md` — interaction points, detection and the aim-first choice, the sight rule,
   detection strategies, instant and channeled flows, the prompt, `AWorldItem` and the pool, interactable patterns,
   today's interactables, server validation.
2. `Plugins/CommonGameFramework/Documentation/ARCHITECTURE.md` — the pickup flow across plugins, the plugin boundaries.
3. `Plugins/CommonGameFramework/Documentation/COMMON_TYPES.md` — `FInteractionOption`, `FInteractionContext`, the
   interaction delegates, `Interaction.Type.*` tags.

## Module Structure

```
InteractionPlugin/
├── Source/InteractionPlugin/
│   ├── Public/
│   │   ├── Components/
│   │   │   ├── InteractionComponent.h        ← on the interactor: detection, the target, TryInteract, channeled flow, server RPCs
│   │   │   └── InteractableComponent.h       ← an interaction point: its place, options, enable/disable, Interact + InteractionHandler
│   │   ├── Types/InteractionTargeting.h      ← the targeting numbers and the aim-first choice (plain functions)
│   │   ├── Detection/
│   │   │   ├── InteractionDetectionStrategy.h← abstract strategy (EditInlineNew)
│   │   │   ├── SphereOverlapDetection.h      ← overlap around the interactor (third person)
│   │   │   └── LineTraceDetection.h          ← camera trace (first person)
│   │   ├── Actors/WorldItem.h                ← pooled item-in-the-world actor (FItemInstance + mesh + pickup)
│   │   ├── Subsystems/WorldItemPoolSubsystem.h ← world subsystem: pool of AWorldItem actors
│   │   ├── UI/InteractionPromptWidget.h      ← code-built prompt ("E — Pick Up X"); follows its point on screen
│   │   └── InteractionPlugin.h               ← module header, log category LogIAP
│   ├── Private/ (mirrors Public)             ← plus InteractionDebug (Interaction.Debug.Draw) and
│   │                                           Testing/InteractionEventRecorder (a reflected listener for tests)
│   └── Tests/                                ← automation tests (Interaction.*)
└── InteractionPlugin.uplugin
```

## Key Classes

### UInteractionComponent (the interactor)

- `InteractionRange` (1,000 uu), `DetectionTickRate` (0.1 s: detection is a timer, never per frame, and runs on the
  locally controlled pawn only), `DetectionStrategy` (instanced), `Targeting` (`FInteractionTargetingSettings`: the aim
  cone, the close reach, the two stick margins, the priority's worth in degrees, the sight slack),
  `CancelMoveThreshold` (50 uu), `ChannelResultTimeout` (2 s: how long a client holds a finished channel for the
  server's result). No damage cancel: the unread `bCancelOnDamage` was removed (G92).
- Its state names points: `NearbyInteractables` (the points in reach: enabled, allowed, within range, seen) and
  `CurrentBestTarget` (the choice among them: the one looked at inside the aim cone, else the nearest within the close
  reach, the current one kept unless beaten by the stick margin); `GetCurrentTargetActor()`. `RefreshDetection()` runs
  one pass now. `CanSeePoint(Point)` is the sight rule; `ScoreCandidate(Point)` orders the points inside the cone
  (overridable).
- `TryInteract(Type)` on the current target; `TryInteractWithPoint(Point, Type)`; `TryInteractWith(Actor, Type)` (the
  actor's point by `FindPointOn`, no target or sight needed); `StartChanneledInteraction(Point, Type, Duration)`
  (returns `InProgress` or the refusal) / `CancelChanneledInteraction()`; `RefreshCurrentTarget()`. `CheckInteraction`
  is the one predicate both machines run.
- Delegates: `OnInteractableFound` / `OnInteractableLost` (drive the prompt; they carry the point as a
  `UActorComponent*`, null in the lost event when the point was destroyed), `OnInteractionStarted`,
  `OnInteractionCompleted` / `OnInteractionFailed`, `OnChanneledProgress`.
- Server RPCs `ServerRPC_RequestInteract`, `ServerRPC_StartChanneledInteraction`,
  `ServerRPC_CancelChanneledInteraction`; `ClientRPC_InteractionResult` reports back.

### UInteractableComponent (the target)

- The component is an interaction point, and what makes an actor interactable: the interaction component takes every
  one of them on the actors its strategy finds, so an actor may carry several. It offers `GetInteractionOptions`,
  `CanInteract` and `Interact` itself; CommonGameFramework's `ICGFInteractableInterface` is not implemented by it or
  anything else.
- Its place is `GetInteractionLocation()`, read live: `PointComponent` (and `PointSocket`) with `PointOffset`, else the
  actor's transform applied to `PointOffset`, else the centre of the owner's colliding bounds. `SetPoint` sets the
  three. The place is not replicated: set it the same way on every machine.
- `CanInteractHandler`: a native hook `CanInteract` asks when bound (a refusal that depends on the interactor).
- `InteractionOptions` (`FInteractionOption`: type tag, display text, priority, hold), `InteractionPriority`,
  `bIsEnabled` (replicated, `BlueprintReadOnly`; change it on the server with `Enable()` / `Disable()` /
  `SetEnabled()`; disabling fires `OnInteractableLost` on anyone targeting it).
- `InteractionHandler`: a `TFunction<EInteractionResult(AActor* Interactor, FGameplayTag Type)>` the owning actor
  binds in `PostInitializeComponents`; `Interact()` runs it where the flow executes (the server), so it is the place for
  authoritative logic (open the door, roll the loot). `OnInteractionTriggered` fires alongside for Blueprint.
- `OptionsModifier`: a native hook that edits the options per interactor; `NotifyOptionsChanged()` /
  `OnOptionsChanged` tell the current interactor to refresh its prompt.
- Two interact keys: an option's `bAlternateKey` puts it on the second; `GetOptionForKey` / `ResolveOption` are the
  one lookup of what a point offers an interactor, and every request (client and server) is refused for a type it
  does not offer them. `PressInteract` / `ReleaseInteract` are the keys; a hold option with `bRepeatWhileHeld` starts
  again while the key is down. `SetStatusText` and `StatusModifier` give the prompt a line about the point's state.

### AWorldItem + UWorldItemPoolSubsystem

- `InitializeFromItem(FItemInstance)`: stores the instance (replicated), builds the "Pick Up <name>" option, shows the
  fallback cube at once, async-loads the `UItemFragment_WorldDisplay` mesh and applies `WorldMaterial`, `WorldScale`
  and `WorldRotation` (the lying pose) on load. Pickup hands the instance to the interactor's inventory
  (`ICGFInventoryInterface`, else a `UInventoryComponent` on the actor) and returns the actor to the pool.
- What replicates is `ItemInstance` and `Rest` (`FWorldItemRest`: the resting location and rotation, the up, whether it
  floats), not the mesh component and not movement. A client builds its copy's looks in `OnRep_ItemInstance`
  (`ShowItem` / `HideItem`, the same functions the server uses) and places it in `OnRep_Rest`. Anything new the item
  shows or the place it rests must go through one of the two, or a client never sees it (G203).
- `SnapToGround` (the server) settles the item: at the water's surface when CommonGameFramework's `UCGFWaterSubsystem`
  says the item is in or just over water (`bFloatOnWater`; the game layer registers the provider, the framework knows
  no world), else on the ground under it; it records `Rest` either way. A floating item is drawn bobbing about `Rest`
  on machines with a view (`GetFloatingPose`, the actor's tick, never on a dedicated server): the drawn transform is
  not the resting place, so settle from `Rest.Location` and `PoseRotation`, never from the actor's current transform.
- `UWorldItemPoolSubsystem::SpawnWorldItem(Item, Location, Rotation)` / `GetWorldItem` / `ReturnWorldItem` /
  `ReturnAllWorldItems`; pre-warmed, capped, despawn timeout. The pool is for runtime drops (loot bursts, inventory
  drops); placed items are regular actors. `SettleItems(Bounds)` settles the active items in some bounds again; the
  pool calls it when the water changes there (`UCGFWaterSubsystem::OnWaterChanged`).
- Pooled items wait hidden, without collision or physics, at `ParkingLocation` (default (0, 0, -100,000), far under a
  flat world's ground). `SetParkingLocation` moves the spot and every waiting item; game code calls it for a world whose
  ground passes through the default (VoxelCharacterPlugin's game mode parks them at a planet's centre).
- `SetGravityCenter` / `ClearGravityCenter` (a planet; the same game mode sets it): spawned items stand upright on the
  direction from it (the requested heading kept), `AWorldItem::SnapToGround` traces along local down and rests the
  mesh's lowest corner on the hit, and `AWorldItem::ApplyRestingPose` turns the placeholder's or the WorldDisplay
  fragment's pose relative to that upright frame. The mesh is the actor's root, so never `SetRelativeRotation` it
  directly: that is the world rotation. Without a centre everything is world-Z.

## Rules

1. **Detection is client-side, interaction is server-side.** The server never runs detection. Every request is checked
   again on the server (the point resolves, its place is within 1.1 x `InteractionRange` of the owner's location, it is
   enabled, `CanInteract`, and the owner does not refuse for itself: `ICGFInteractionSourceInterface::IsInteractionRefused`,
   a seated character) before `Interact` runs. An owner that refuses is offered no target either. Range is measured to the point's place, never to the actor's origin.
   Sight, the aim cone and the close reach are the client's way to pick a target and never part of this check: do not
   add them to `CheckInteraction`. Detection runs exactly while the owning pawn is locally controlled, re-checked
   on every controller change: a respawned pawn runs BeginPlay before it is possessed, so a BeginPlay-only check leaves
   it blind (no target, E does nothing) for the rest of the session.
2. **Channeled interactions complete on the server only (G92).** The server runs the channel from
   `ServerRPC_StartChanneledInteraction` (after `CheckInteraction`, `CanInteract` included, and with the option's
   `HoldDuration` as the floor) and calls `Interact` when it completes, answering a remote owner with
   `ClientRPC_InteractionResult`. The owning client's copy only drives `OnChanneledProgress`: it holds at full progress
   until that answer ends it, and gives up after `ChannelResultTimeout`. Never call `Interact` from client code.
3. **Never `LoadSynchronous` a world mesh in gameplay code.** Async-load through the streamable manager; the fallback
   mesh covers the gap.
4. **Options are data, logic is the handler.** Prompt text and hold rules live in `InteractionOptions`; what happens
   lives in `InteractionHandler` (or a Blueprint override of `GetInteractionOptions` for context-dependent options such
   as a locked door).
5. **Interactable actors that keep state replicate it themselves** (door state, chest opened, container searched) and
   `Disable()` their component when they are spent so the prompt dies on every machine.
6. **New interaction kinds are new tags** (`Interaction.Type.*` in CommonGameFramework), never new enum values.
7. **Every interactable needs a simple collision shape, and it must cover the body.** `USphereOverlapDetection` queries
   simple shapes only, so a mesh exported without simple collision is invisible to detection (no prompt, E does
   nothing). Give such actors their own query-only box (the dungeon wall torch and container do). The box also places
   the default point (the centre of the owner's colliding bounds) and tells the sight rule what counts as the thing
   itself: when the body is another actor's (an instanced mesh, the wall), a box that does not cover it leaves the
   point hidden behind its own body. Reshape the box, do not widen `Targeting.SightSlack`. An interactable used from
   inside or on top of itself (the elevator's car) gets a point of its own with `PointOffset` or `SetPoint`. `vox.Interact detect` and the
   `VoxelWorlds.POI.InteractionDetection` tests go through detection; plain `vox.Interact` does not.
8. **Per-player prompt text uses `OptionsModifier`; state changes call `NotifyOptionsChanged()`.** The prompt reads
   `GetInteractionOptions` for the local pawn, so a native `OptionsModifier` can tailor text to the interactor (a dark
   torch reads "Light torch" only to someone carrying a flame). When an interactable's options or text change, call
   `NotifyOptionsChanged()` on every machine: the interaction component re-announces its current target and the prompt
   refreshes. An interactor whose own state changes what targets offer calls `RefreshCurrentTarget()`.
9. **A point named in a request must resolve on the server.** A point is a default subobject of its actor, or made on
   the server and replicated, or made on both machines under one name and marked net addressable. A point made at run
   time on one machine only arrives as null and is answered `Failed`.
10. **World items rest on the ground and go back to the pool.** `SnapToGround()` runs at spawn and after the real mesh
   loads; pickup returns the actor through `UWorldItemPoolSubsystem::ReturnWorldItem` (resetting it alone left it
   counted as active until its despawn timer and could exhaust the pool).

## Build.cs Dependencies

```csharp
PublicDependencyModuleNames:  Core, CoreUObject, Engine, NetCore, GameplayTags, CommonGameFramework
PrivateDependencyModuleNames: ItemInventoryPlugin (AWorldItem), UMG, Slate, SlateCore (prompt widget)
```

## Logging and Tests

- Log category `LogIAP` (`InteractionPlugin.h`).
- The debug drawing: `Interaction.Debug.Draw 1` (not in Shipping) draws each pass of the local player: every point of
  the detected actors (green the target, yellow in reach, red out of reach or unseen), its sight line, its angle and
  distance.
- The detection passes' time is a CSV profile's column, `InteractionPlugin/GameThread/Detection` (ms a frame; G522 was measured
  with it).
- Tests in `Source/InteractionPlugin/Tests/`: `Interaction.Points.*` (a point's place, two points on one actor, the
  server's range to the point, an unresolved point, a request by actor, a point that moves, the prompt's clamp),
  `Interaction.Targeting.*` (the choice without a world: aim against nearness, the close reach, the stick, priority,
  ties, the angle; and with one: a detection pass, sight, a target that dies), `Interaction.Flow.LineTraceAndInteract` (the line-trace strategy detects
  an interactable, `TryInteractWith` runs its handler, a disabled or out-of-range one fails), `Interaction.Flow.SourceRefuses`,
  `.RefusingSourceDetectsNothing` and `.SourceWithoutAnswer` (an owner that refuses for itself: both machines refuse, no
  target is offered, and an owner without the interface refuses nothing), `Interaction.Channeled.*`
  (simulated server/client in one world with `CGFTesting::FRPCCall`: the server alone runs the handler, at the option's
  hold whatever the client asked; the server's refusals, the client's wait and timeout, cancels on both sides) and
  `Interaction.WorldItem.SnapAlongGravity` (a world item resting along a planet's gravity). VoxelWorldPOI's
  `VoxelWorlds.POI.InteractionDetection.*` covers detection of self-shaped interactables and each one as the target of
  a whole pass. `Tests/InteractionTestHelpers.h` has the world, the interactor and the simulated server and client.
  Not covered yet: the pool's return-and-reuse cycle.
