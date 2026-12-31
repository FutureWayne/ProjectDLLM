// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "UObject/Interface.h"
#include "ArenaGrenadePortal.generated.h"

class AArenaGrenadeBase;
class UPrimitiveComponent;

UINTERFACE(BlueprintType)
class ARENA_API UArenaGrenadePortal : public UInterface
{
	GENERATED_BODY()
};

/** A portal uses the same destination and passage events for swept and overlapping projectiles. */
class ARENA_API IArenaGrenadePortal
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintImplementableEvent, BlueprintCallable, BlueprintAuthorityOnly, Category = "Portal")
	bool RouteGrenade(AArenaGrenadeBase* Grenade, UPrimitiveComponent* EntryComponent, FVector& ExitLocation, FVector& ExitDirection);
};
