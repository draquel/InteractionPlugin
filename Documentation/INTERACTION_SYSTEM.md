# Interaction System

> State as of 2026-12-20 (interaction points and aim-first targeting, D296; before it, code review CR5).

## Overview

The design of InteractionPlugin: interaction points, detection and the aim-first choice of a target, the interaction
component's instant and channeled flows, the interactable component, the prompt, the world item actor and its pool, and
server validation. How the plugin fits with
ItemInventoryPlugin and EquipmentPlugin is in `Plugins/CommonGameFramework/Documentation/ARCHITECTURE.md`. Module
`InteractionPlugin`, log category `LogIAP`.

---

## Interaction Points

An interaction point is one `UInteractableComponent`: a place, a prompt, options and an enabled state of its own. An
actor may carry several (a vehicle's doors, its trunk and its fuel cap); every actor that had one interactable has one
point. The interactor's state, its requests and its RPCs name a point, not an actor: `NearbyInteractables` and
`CurrentBestTarget` hold points, and `GetCurrentTargetActor()` gives the target's owner.

A point's place is `GetInteractionLocation()`, read live on every use, so it follows a moving owner or component:

| Set on the point | Its place |
|---|---|
| `PointComponent` (and `PointSocket`), with `PointOffset` | The component's (the socket's) transform applied to the offset |
| `PointOffset` only | The actor's transform applied to the offset |
| Nothing (the default) | The centre of the owner's colliding bounds; the owner's origin for an owner with no colliding component |

`SetPoint(Component, Socket, Offset)` sets the three from C++ or Blueprint. The place is not replicated: set it the same
way on every machine (a constructor, or a call made on every machine).

**Several points on one actor, over the network.** A request names its point in an RPC, so the server must be able to
resolve the client's reference to it. A point is reachable when it is a default subobject of its actor (made in the
constructor), or made on the server and replicated, or made on both machines under one name and marked net addressable
(`SetNetAddressable`). A point made at run time on one machine only does not resolve on the other, and the server
answers `Failed`.

---

## Detection System

### Detection Loop

`UInteractionComponent` does not detect every frame. A timer every `DetectionTickRate` (0.1 s) runs `TickDetection()`:

```
1. DetectionStrategy->DetectInteractables(Owner, InteractionRange) → candidate actors
2. every UInteractableComponent of those actors is a point; a point is in reach when it is enabled, its CanInteract
   allows the owner, its place is within InteractionRange of the owner's location, and it is seen (the sight rule)
   → NearbyInteractables
3. the choice (InteractionTargeting::Choose) names the target among the points in reach, or none
4. when the target changes: OnInteractableLost for the old one, OnInteractableFound for the new one
```

The two events are CommonGameFramework's and carry the point as a `UActorComponent*` (a receiver that needs the
interactable casts). The lost event carries null when the target was destroyed (an item another player picked up): it
still fires, once, so a prompt comes down. The target's `OnOptionsChanged` is followed while it is the target, so a
change of prompt text (a torch lit or put out) re-announces it through `OnInteractableFound`.

`RefreshDetection()` runs one pass now, on a locally controlled owner or one with no controller (a test, a script
after a teleport), without waiting for the timer.

**Detection runs only on the locally controlled pawn.** The server never detects; it checks requests when they arrive.
The timer starts and stops with local control, not with BeginPlay: the component binds the owning pawn's
`ReceiveControllerChangedDelegate` and re-evaluates `IsLocallyControlled()` at BeginPlay and on every possession change.
A respawned pawn is spawned (BeginPlay) before the game mode possesses it; gating only at BeginPlay would leave it with
no detection, so `TryInteract` would have no target. Losing local control clears the nearby list and broadcasts
`OnInteractableLost` for the current target.

### The Choice (aim first)

Range says what is in reach; among the points in reach, the one the player looks at is the target (D296). The view is
the player's camera, or the owner's location and forward vector for an owner with no player. `InteractionTargeting`
(`Types/InteractionTargeting.h`) is the choice as plain functions over plain data, tested without a world:

```
angle of a point = degrees between the view's direction and the line from the view to the point's place
                   (180 for a point at the view's own location)

1. the points whose angle is within AimConeDegrees: the best score wins
       score = -(angle - InteractionPriority * PriorityDegrees)        ScoreCandidate, overridable
2. with none in the cone, the points within CloseReach of the owner: the nearest wins (arm's reach, no aiming:
   an item at the feet, a thing beside or behind the player)
3. with none of either: no target
```

The current target is kept in whichever of the two groups is chosen from, unless another point beats it by the stick
margin (`StickDegrees` of score in the cone, `StickDistance` by nearness), so the target does not flicker between two
near-equal points while the player stands still. Ties go to the nearer point, then to the point whose path name sorts
first; the current target wins every tie.

The numbers are `UInteractionComponent::Targeting` (`FInteractionTargetingSettings`), changeable in play:

| Value | Default | What it does |
|---|---|---|
| `AimConeDegrees` | 25 | A point within this angle of the view's direction can be chosen by aim |
| `CloseReach` | 150 uu | With nothing in the cone, the nearest point within this distance of the owner is the target |
| `StickDegrees` | 4 | In the cone, another point takes the target only when its score is better by more than this |
| `StickDistance` | 25 uu | By nearness, another point takes the target only when it is nearer by more than this |
| `PriorityDegrees` | 2 | Each step of a point's `InteractionPriority` counts as this many degrees nearer the view's centre |
| `SightSlack` | 20 uu | A blocking hit this close to the point's owner's colliding bounds does not hide the point |

`ScoreCandidate(Point)` is a `BlueprintNativeEvent`: a game can override it (prefer quest objects). It orders the points
inside the cone and nothing else: the cone tests the angle itself, and nearness decides when the cone is empty.

### The Sight Rule

A point behind a wall is not in reach. `CanSeePoint(Point)` traces from the pawn's view location
(`APawn::GetPawnViewLocation`; the owner's location for an owner that is no pawn) to the point's place on the Visibility
channel, simple collision. The interactor's owner, the actors attached to it and the point's owner are ignored. A
blocking hit on a pawn or on an actor with an interactable is skipped and the trace goes on (at most 8 times): another
player or another interactable does not hide a point. Any other blocking hit hides the point, unless it lies inside the
point's owner's colliding bounds grown by `SightSlack` (inside a ball of the slack round the place, for an owner with no
colliding component): a point's body may belong to another actor (a container's instanced mesh, the wall a torch hangs
on), and a dropped item's centre can sit a few centimetres under the terrain's collision.

Sight, the cone and the close reach are the client's way to pick a target, and never part of a request's validation.
The server has no camera for the player and no reason to trust one: it checks that the point resolves, is enabled, is
within range and allows the interactor (see "Interaction Validation on the Server"), and a request by actor
(`TryInteractWith`) works with the interactor facing away or with something between them.

### The Debug Drawing

`Interaction.Debug.Draw 1` (not in Shipping builds) draws each pass of the local player for the pass's length: a sphere
at every point of the detected actors (green the target, yellow in reach, red out of reach or unseen), the sight line to
each point in range (red to the hit where it was blocked, with a dot at the hit) and a line of text at each point: its
owner and name, its angle, its distance. It is the tool for tuning the six values and for placing a point.

### Detection Strategies

`UInteractionDetectionStrategy` is an abstract `EditInlineNew` object, instanced on the component and configurable per
actor; subclasses implement `DetectInteractables(SourceActor, InteractionRange, OutCandidates)`.

- **`USphereOverlapDetection`**: `OverlapMultiByChannel` with a sphere of `InteractionRange` around the source actor on
  `CollisionChannel` (`ECC_WorldDynamic`); every overlapped actor is a candidate. Overlaps see simple collision only, so
  an interactable needs a simple shape. Third-person use.
- **`ULineTraceDetection`**: a trace of `InteractionRange` from the player camera along its view (the actor's location
  and forward without a player controller) on `CollisionChannel` (`ECC_Visibility`); the first hit, or every hit with
  `bMultiTrace`. First-person use.

---

## Interaction Flow

### Instant Interaction

```
Interact input → UInteractionComponent::TryInteract(InteractionType)
    → TryInteractWithPoint(CurrentBestTarget, Type)
        → CheckInteraction: the point resolves, is enabled, is within InteractionRange (to its place), CanInteract,
          and the owner does not refuse for itself (a seated character)
        → client: ServerRPC_RequestInteract(Point, Type), returns InProgress
              server checks again (see Multiplayer), runs Interact, answers with ClientRPC_InteractionResult
              → OnInteractionCompleted (Success) or OnInteractionFailed on the client
        → server / standalone: OnInteractionStarted, UInteractableComponent::Interact(Owner, Type),
              OnInteractionCompleted or OnInteractionFailed, returns the result
```

`TryInteractWith(Actor, Type)` is the request by actor (a script, an AI, `vox.Interact`): it takes the actor's point
with `FindPointOn(Actor)` and goes on as `TryInteractWithPoint`. It needs no target, no sight and no facing.
`FindPointOn` takes, among the actor's enabled points that the request check allows here (within range, `CanInteract`),
the one with the smallest angle off the view, then the nearer, then the path name; when the check allows none, the same
choice among its enabled points, and the request is refused. On an actor with several points the request therefore goes
to one that can answer. A caller that means one point (or has just turned the view: the camera's view is the one of its
last update) names it with `TryInteractWithPoint`.

### Channeled Interaction

For interactions that take time (an option with `bRequiresHold` and a `HoldDuration`):

```
StartChanneledInteraction(Point, Type, Duration) → EInteractionResult:
    CheckInteraction; the point must offer the option (the first one when Type is empty)
    length = Duration, never shorter than the option's HoldDuration when it has bRequiresHold (ResolveChannelDuration)
    client: also ServerRPC_StartChanneledInteraction; the server runs CheckInteraction (with the 1.1 range
        tolerance, CanInteract included) and ResolveChannelDuration itself and starts its own channel, or answers the
        refusal with ClientRPC_InteractionResult
    state Channeling (the tick is turned on), OnInteractionStarted; returns InProgress

Tick while Channeling (TickComponent), on both machines:
    cancel when the point is gone or disabled, the owner moved more than CancelMoveThreshold (50 uu)
    from where it started, or the point's place is beyond 1.1 x InteractionRange
    progress = elapsed / length → OnChanneledProgress
    at the length:
        server / standalone: UInteractableComponent::Interact, OnInteractionCompleted or OnInteractionFailed, back to
            Idle; a remote owner gets the result by ClientRPC_InteractionResult
        client: hold at full progress until the server's result arrives (it ends the channel and fires
            OnInteractionCompleted or OnInteractionFailed); after ChannelResultTimeout (2 s) more, cancel

CancelChanneledInteraction(): client also sends ServerRPC_CancelChanneledInteraction; OnInteractionFailed(Cancelled).
    A cancel on the server (the player moved, the target went away) tells a remote owner with a Cancelled result.
```

`Interact` runs on the server only (G92): the owning client's channel is a progress display that ends with the server's
answer, so an interaction handler never runs on a client. The length is the server's: a client asking for less than the
option's hold still waits the hold. Progress is not replicated; each machine counts its own. The component has no
damage cancel: the old `bCancelOnDamage` flag was never read, and the framework has no damage notification to wire it
to (damage lives in the game layer's combat component), so it was removed; a game that wants it calls
`CancelChanneledInteraction` from its own damage event on the server. Tests: `Interaction.Channeled.ServerCompletes` and
`Interaction.Channeled.Refusals` (simulated server/client in one world); over a real connection, the game module's
`VoxelEngine.Replication.Framework` (a dedicated server and a client in PIE: a held option the server completes after
its hold with its copy of the player, and `ClientRPC_InteractionResult` ending the client's channel), run by the
in-editor gate.

### Two Keys, and Holds From a Key

A point offers a player at most one option on each of two interact keys (the vehicle plan's P4, D305): the first in
its offered list with `bAlternateKey` false is the first key's, the first with it true the alternate key's
(`UInteractableComponent::GetOptionForKey`; `UInteractionComponent::GetOfferedOption` asks it for the owner). "What a
point offers one interactor" is its `InteractionOptions` as `OptionsModifier` leaves them, and nothing while it is
disabled; `ResolveOption(Interactor, Type)` is the one lookup of the option a request means (an invalid type is the
first key's option). Every request goes through it: `TryInteractWithPoint`, `StartChanneledInteraction`, the channel's
length and `Interact` itself refuse a type the point does not offer that interactor with `Failed`, on the client before
anything is sent and on the server whatever the client sent. A point with one option behaves as before.

The keys are `PressInteract(bAlternate)` and `ReleaseInteract(bAlternate)`, called on the machine that owns the
interactor:

- A press uses the option the current target offers on that key. An option that runs at once goes on as
  `TryInteractWithPoint`; a hold option starts a channel of its `HoldDuration`. With no target, or nothing offered on
  the key, the press is `Failed` and nothing is sent.
- A release cancels the hold that key started, and only that one. A client whose hold has run its time and waits for
  the server's answer keeps waiting: the server has completed it or is about to, and a cancel there would report a
  hold cancelled that the server then completes.
- **A repeating hold** (`bRepeatWhileHeld`) starts again each time it completes with `Success`, for as long as the key
  stays down and the target is still the point the key went down on. The handler runs once per completed hold, on the
  server; any other answer ends it. Pouring fuel is a one-second hold that repeats. Each second is a request of its
  own, checked again by the server.

Tests: `Interaction.Flow.TwoKeys`, `.OneOptionUnchanged`, `.OfferedPerPlayer`; `Interaction.Channeled.PressAndRelease`,
`.Repeats`, `.RepeatStaysOnItsPoint`, `.ReleaseWhileWaiting`.

---

## World Item Actor

### AWorldItem Lifecycle

```
POOLED (hidden, parked) → InitializeFromItem → ACTIVE (in the world) → picked up      → POOLED
                                                      └──────────→ despawn timeout → POOLED
```

**`InitializeFromItem(FItemInstance)`** (the server):
1. Store the instance (`ItemInstance`, replicated).
2. Show the item (`ShowItem`, which a client runs too, from `OnRep_ItemInstance`): the fallback cube at a quarter scale
   at once (items without a world mesh would otherwise be invisible pickups), collision on, physics off; look up the
   definition through `UItemDatabaseSubsystem` and, when it has a `UItemFragment_WorldDisplay` mesh, request it
   asynchronously.
3. Add the "Pick Up <name>" option (`Interaction.Type.Pickup`) to the `UInteractableComponent` and enable it.
4. Record where the item stands (`Rest`, replicated; below).
5. On load (`OnMeshLoaded`, every machine): set the mesh, `WorldMaterial` and `WorldScale`. The server then applies
   `WorldRotation` as the resting pose (`ApplyRestingPose`) and settles the item again (`SnapToGround()`), because the
   real mesh's bounds differ from the placeholder's.

**Settling (`SnapToGround`, the server).** The item rests on what is below it: it traces 500 uu down (from 50 uu above
itself) for `ECC_WorldStatic` and rests the mesh's lowest corner 1 uu over the hit; with no hit it stays where it was
dropped. Water comes first (`bFloatOnWater`, on by default): the item asks `UCGFWaterSubsystem` for the water over its
position (the next section), and in the water, or within the trace's 500 uu over it, it rests at the surface straight
over where it is, `FloatSubmersion` (0.6) of its height under the surface. The ground keeps it where the ground lies
between the item and the surface (a pier), where the water over the ground is shallower than `MinFloatWaterDepth`
(20 uu), where something solid lies between an item under water and the surface over it (a flooded cave's roof), and
where the provider says the place holds no water (a dry cave below the level). The settle runs at the spawn, after the
mesh loads, and when the water changes (`UWorldItemPoolSubsystem::SettleItems`).

**The resting place (`Rest`, `FWorldItemRest`).** Every settle records the item's location, its rotation, the up it
rests along and whether it floats. The item does not replicate movement: a client places its copy by `OnRep_Rest`, so
the server's second settle and the resting pose reach it (before, a client kept the place and the pose its copy first
arrived with, 12 uu off after the mesh loaded: G203). The server keeps the resting rotation apart (`PoseRotation`), so a
later settle starts from the pose and not from the rotation the item is drawn with.

**The bob.** A floating item (`IsFloating()`) ticks on every machine with a view, never on a dedicated server, and is
drawn about its resting place: `GetFloatingPose` adds a rise and fall along the rest's up (`FloatBobAmplitude` 2.5 uu,
`FloatBobPeriod` 2.8 s, a phase from the place so items dropped together do not move as one) and a small rock
(`FloatRockDegrees` 3). It is drawn, not replicated: each machine uses its own clock, `Rest` never changes, and an item
nobody has seen in the last half second is left as it is. The tick is off for every item that does not float.

On the same machines a floating item's mesh draws custom depth (`bCustomDepthWhileFloating`, on by default; off again
when it no longer floats). A water material that shades by the water's depth, or draws foam where the water is thin,
takes an item lying just under the surface for a shallow bed; with the item in custom depth it can tell the two apart
(this project's water draws no shore foam over it, as over a swimmer).

**Pickup (`OnPickupInteraction`, the component's handler):** find the interactor's inventory through
`ICGFInventoryInterface` (else a `UInventoryComponent` on the actor), `TryAddItem(ItemInstance)`; on success return the
actor through `UWorldItemPoolSubsystem::ReturnWorldItem`. On failure (inventory full) the item stays.

**`ResetForPool(ParkingLocation)`:** cancel the mesh load, hide, collision and physics off, clear the mesh (`HideItem`,
which a client runs when its copy's instance is cleared), disable and clear the interactable's options, clear the
instance and the resting place, detach, move to the parking location.

Never `LoadSynchronous` a world mesh in gameplay code: one mesh is a hitch, a loot burst of fifty is a freeze.

### In Water

The framework knows no world, so the water is whatever the game layer registers with CommonGameFramework's
`UCGFWaterSubsystem` (an object implementing `ICGFWaterSurfaceInterface`; `Plugins/CommonGameFramework/Documentation/COMMON_TYPES.md`).
`AWorldItem::SnapToGround` asks it for the surface over the item's position: the point of the surface, its up, the
item's depth and whether water is really there. In this project VoxelCharacterPlugin's `UVCWaterSurfaceBridge` answers
from the voxel world's water levels, on a plane (the level is a world Z), an island, a block world and a planet (the up
is the radial and the level a radius). With no provider there is no water and an item settles as it did before.

The answer is read per settle and never kept: a world may have several bodies of water, and a body's level may change.
When the water's owner says it changed (`UCGFWaterSubsystem::NotifyWaterChanged(Bounds)`, or the provider being set or
cleared), the pool settles the active items inside the bounds again (`UWorldItemPoolSubsystem::SettleItems`, bound to
`OnWaterChanged`); nothing polls. A change of the ground under an item (a dig) does not move it; game code may call
`SettleItems` for the place.

Tests: `Interaction.WorldItem.FloatsOnWater` (a plane and a sphere from `UCGFTestWaterSurface`: the surface, the
submersion, the bob, a pier, shallow water, a roof, a dry place, a changed level, no provider); with a voxel world,
VoxelCharacterPlugin's `VoxelCharacter.Water.ItemFloats.*`; over a connection, the game module's
`VoxelEngine.Replication.Framework` (the client's copy shown, at the server's resting place, bobbing).

### On a Planet

With the pool's gravity centre (`UWorldItemPoolSubsystem::SetGravityCenter`, set by VoxelCharacterPlugin's game mode on a
planet) a spawned item stands upright on the direction from the centre, its requested heading kept;
`AWorldItem::SnapToGround` traces along local down and rests the mesh's lowest corner (from its local bounds) 1 uu over
the hit; and the resting pose (the placeholder's zero, the WorldDisplay fragment's `WorldRotation`) is applied on top of
that upright rotation by `AWorldItem::ApplyRestingPose`. The mesh component is the root, so its relative rotation is the
world rotation: setting the pose directly tipped every planet drop over (G22). Without a centre all of this is world-Z.
Test: `Interaction.WorldItem.SnapAlongGravity`.

---

## Object Pooling

### UWorldItemPoolSubsystem

`UWorldSubsystem`, `Subsystems/WorldItemPoolSubsystem.h`.

```
Configuration:
    InitialPoolSize = 50          pre-spawned from OnWorldBeginPlay
    PreWarmBatchSize = 10         actors spawned per pre-warm timer tick
    MaxPoolSize = 200             cap on pooled + active actors
    DespawnTimeout = 300 s        an active item returns to the pool after this (0 = never)
    bExpandPoolOnDemand = true    spawn a new actor when the pool is empty, up to MaxPoolSize
    ParkingLocation = (0, 0, -100,000)

API:
    AWorldItem* SpawnWorldItem(Item, Location, Rotation)   a pooled actor, placed and initialised
    AWorldItem* GetWorldItem()                             a pooled actor, or nullptr when exhausted
    void ReturnWorldItem(AWorldItem*)                      ResetForPool and back to the pool
    int32 SettleItems(Bounds)                              settle the active items in the bounds again (the water changed)
    void ReturnAllWorldItems()                             every active item back (level cleanup)
    SetParkingLocation, SetGravityCenter / ClearGravityCenter
```

The despawn timer starts when an item becomes active and is cleared when it returns; a player walking toward an item does
not reset it.

Items placed by level designers are ordinary actors, not pooled. The pool is for runtime drops: loot bursts and
inventory drops.

---

## InteractableComponent Details

### Configuration Patterns

**Single interaction (an item pickup):**
```
InteractionOptions:
  [0] Type=Interaction.Type.Pickup, Text="Pick Up", Priority=0, bRequiresHold=false
```

**Several options (a container):**
```
InteractionOptions:
  [0] Type=Interaction.Type.Open, Text="Open", Priority=0, bRequiresHold=true, HoldDuration=1.0
  [1] Type=Interaction.Type.Inspect, Text="Inspect", Priority=1, bRequiresHold=false
```

**Context-dependent (a locked door):** override `GetInteractionOptions` in Blueprint, or bind the native
`OptionsModifier`, to show "Open" only to an interactor holding the key and "Locked" to everyone else. Call
`NotifyOptionsChanged()` when the state behind the text changes.

### Behaviour

`Interact(Interactor, Type)` runs the owner's `InteractionHandler` (bound in C++) and fires `OnInteractionTriggered`
for Blueprint; it runs where the flow executes, the server.

### The Prompt

`UInteractionPromptWidget::ShowPromptForPoint(Point)` shows what the point offers the player and follows the point on
screen. The lines (`BuildLines`, which the tests read) are the point's status line when it has one, then a row for each
interact key it offers this player an option on: the key's label (`DefaultKeyText`, `AlternateKeyText`: E and G),
"hold" for a hold option, and the option's text ("[E] hold  Pour from can (12 L)"). While the player's hold on the
point runs, a bar under the rows shows its progress; the widget reads the owning pawn's interaction component in its
own tick. A point that offers the player nothing still gets a prompt when it has a status line ("needs a tire pump").

**The status line** is a line about the point's state above its options ("Fuel cap  ·  12 / 50 L"):
`UInteractableComponent::SetStatusText`, not replicated, set by each machine that shows prompts from state it already
has. `StatusModifier` tailors it to one interactor (`GetStatusTextFor`; a fuel cap adds "needs a fuel can" for
somebody who carries none). What a point offers can depend on what the interactor carries, which the point is never
told about, so each detection pass compares the current target's offer for the owner (its status line and each key's
option) with the one last announced and fires `OnInteractableFound` again when it changed
(`Interaction.Prompt.Lines`, `.StatusForInteractor`, `Interaction.Targeting.OfferChangeReannounces`).

The prompt's place:
each frame it projects the point's place, adds `ScreenOffset` (48 px up), and keeps the result `EdgePadding` (64 px)
inside the viewport (`ClampToViewport`). When the place cannot be projected (it is behind the camera) or `bFollowPoint`
is off, the prompt sits at `FallbackAnchor` (a fraction of the viewport; the character's controller sets 0.5, 0.7). A
point that dies hides the prompt. The widget places itself; its owner adds it to the viewport and sets no anchors.

`ShowPromptText(Text)` shows the prompt with a text of its own and no point, at `FallbackAnchor` with the key's label:
a seated player's "Get out", or "Stop to get out" (the character's controller shows its seat's line this way). The next
`ShowPromptForPoint` replaces it, `HidePrompt` or an empty text ends it.

### Enable / Disable

`bIsEnabled` decides whether detection sees the component. It replicates and is `BlueprintReadOnly`: change it on the
server with `Enable()`, `Disable()` or `SetEnabled()` (`OnStatusChanged` fires). Use cases: a looted chest, an NPC in
combat, a door while it animates. Disabling fires `OnInteractableLost` on any player targeting it, on that player's
next pass. `CanInteractHandler` is the native hook for a refusal that depends on the interactor (beside
`InteractionHandler` and `OptionsModifier`): when bound, `CanInteract` asks it.

### Today's Interactables

Each of the project's interactables, checked in play with the drawing on (2026-12-20, third person, VoxelDemo and its
tiled dungeon): where its default place is, whether it is seen from where a player stands, and whether it is the target
when looked at.

| Interactable | Its place | Result |
|---|---|---|
| `AWorldItem` (a dropped item) | Its bounds' centre | An item the player drops lands about 1.5 m ahead and is the target with the camera level; seen although its centre can sit under the terrain (the slack). Of three items 0.8 to 2 m apart, each is the target when aimed at |
| `APOILootChest` | Its bounds' centre, 32 above its origin | Seen; the target from 1.6 m unaimed and when looked at |
| `APOICampsite` | The centre of the fire's and the bench's bounds, between the two | Seen; the target when looked at from 2.2 m, and by the close reach from 1.4 m |
| `APOIDungeonContainer` | Its query box's centre (the box is its root and encloses the crate) | Seen; the target when looked at |
| `APOIDungeonDoor` | The leaf's centre, 116 above the floor; it follows the leaf as it swings | Seen and the target shut (2.2 m) and open (from the other side, 3.2 m) |
| `APOIDungeonTorch` | Its query box's centre, 20 out from the wall | Seen; the target when looked at from 1.6 m |
| `APOIElevatorCallPost` | The post's centre, 61 above the pad | Seen; the target when looked at from 2.1 m |
| `APOIElevatorCar` | A point of its own: the middle of the car, 100 above the platform's top (`PointOffset`) | The default place was in the floor under the rider, out of arm's reach from the platform's edge. With its own point: the target from anywhere on the platform, looking outward or inward, and from beside the pad |

An interactable used from inside or on top of itself needs a point of its own (the elevator's car); one whose body is
another actor's needs a query box that covers that body (rule 7 in the plugin's instructions), not a wider slack.

---

## Multiplayer Specifics

### Interaction Validation on the Server

```cpp
EInteractionResult UInteractionComponent::CheckInteraction(const UInteractableComponent* Point, FGameplayTag InteractionType,
    float RangeTolerance) const
{
    if (!IsValid(Point) || !Point->GetOwner() || !GetOwner()) return EInteractionResult::Failed;   // the point resolves
    if (Distance(GetOwner()->GetActorLocation(), Point->GetInteractionLocation()) > InteractionRange * RangeTolerance)
        return EInteractionResult::OutOfRange;
    if (!Point->IsEnabled()) return EInteractionResult::Failed;
    if (!Point->CanInteract(GetOwner(), MakeContext(Point, InteractionType))) return EInteractionResult::NotAllowed;
    if (GetOwner()->Implements<UCGFInteractionSourceInterface>() && ICGFInteractionSourceInterface::Execute_IsInteractionRefused(GetOwner()))
        return EInteractionResult::NotAllowed;                                                      // the owner refuses for itself
    return EInteractionResult::Success;
}

void UInteractionComponent::ServerRPC_RequestInteract_Implementation(UInteractableComponent* Point, FGameplayTag InteractionType)
{
    const EInteractionResult Check = CheckInteraction(Point, InteractionType, 1.1f);   // 10% for latency
    if (Check != EInteractionResult::Success)
    {
        ClientRPC_InteractionResult(Point, InteractionType, Check);
        return;
    }
    ClientRPC_InteractionResult(Point, InteractionType, Point->Interact(GetOwner(), InteractionType));
}
```

`CheckInteraction` is the one predicate (code review decision D-CR16): the client runs it before it sends (without the
tolerance), so most refusals never reach the network, and both server RPCs, the instant request and the channeled start,
run it again (G92 added the channeled start's `CanInteract`). The 10% range tolerance absorbs the
client being slightly ahead of where the server sees it. It keeps exactly these five checks: the point resolves, it is
within range measured from the owner's location to the point's place, it is enabled, its `CanInteract` allows the
interactor, and the owner does not refuse for itself (`ICGFInteractionSourceInterface::IsInteractionRefused`: a seated
character interacts with nothing, and the server refuses a seated player's request whatever its client sent; the
vehicle plan's P3b). An owner that refuses is also offered nothing: the detection pass clears its targets, so no
prompt shows for what a request would be refused. Beside the predicate, a request has to be for an option the point
offers that interactor (`ResolveOption`; "Two Keys, and Holds From a Key"): the server answers `Failed` to a type the
point does not offer the player who asked, so a modified client cannot run an option its player was not shown. An
option that takes a hold (`bRequiresHold` with a `HoldDuration` over 0) never runs at once: `TryInteractWithPoint`
returns `Failed` for it on every machine, and the server answers `Failed` (and logs a warning) to a request for it,
so only the channel the server times completes a hold, and a modified client cannot have a held second's effect
without its second (`Interaction.Channeled.HoldIsHeld`). Sight, the aim cone and the close reach are never in it (see "The
Sight Rule"). A point the server cannot
resolve arrives as null and is answered `Failed`; a channeling client ends its channel on any answer whose point is
null.

Tests: `Interaction.Points.*` (the place, two points on one actor, the server's range to the point, an unresolved
point, a request by actor, a point that moves, the prompt's clamp) and `Interaction.Targeting.*` (aim against nearness,
the close reach, the stick, priority, ties, the angle, a detection pass, sight, a target that dies); the POI
interactables through a whole pass in `VoxelWorlds.POI.InteractionDetection`.

### World Item Replication

`AWorldItem` replicates (`bReplicates`, not always relevant) two properties: `ItemInstance` and `Rest`. Its mesh
component does not replicate, so a client builds what its copy shows from the instance (`OnRep_ItemInstance`: `ShowItem`
for a valid instance, the placeholder and then the definition's mesh, material and scale; `HideItem` when the server
clears it) and places it by the resting place (`OnRep_Rest`). Before this a client's copy had no mesh and was not
visible at all on a dedicated server's client (G203). Clients see the item vanish when the server returns it to the
pool and their inventory update through the `FFastArraySerializer`; the pickup itself happens only on the server.
