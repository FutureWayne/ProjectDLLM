// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Inventory/ArenaInventoryItemInstance.h"
#include "Weapon/ArenaTacticalGrenade.h"
#include "ArenaTacticalGrenadeItemInstance.generated.h"

class AArenaCharacter;

/** A missing target reference must never turn an in-flight command into a new throw. */
USTRUCT()
struct ARENA_API FArenaTacticalCommand
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AArenaTacticalGrenade> Target;

	UPROPERTY()
	EArenaTacticalAction Action = EArenaTacticalAction::Throw;

	UPROPERTY()
	uint32 Revision = 0;
};

/** The secondary source owns the command, independently of its projectile's remaining fuse. */
UCLASS()
class ARENA_API UArenaTacticalGrenadeItemInstance : public UArenaInventoryItemInstance
{
	GENERATED_BODY()

public:
	static UArenaTacticalGrenadeItemInstance* Find(const APawn* Pawn);
	const FArenaTacticalCommand& GetCommand() const { return Command; }
	void BeginThrow();
	void TrackGrenade(AArenaTacticalGrenade* Grenade);

private:
	friend class AArenaTacticalGrenade;

	virtual void OnRemoved() override;
	void UpdateGrenade(AArenaTacticalGrenade* Grenade);
	void ReleaseGrenade(AArenaTacticalGrenade* Grenade);
	void ResetCommand();

	UFUNCTION()
	void OnRep_Command();

	UPROPERTY(ReplicatedUsing = OnRep_Command)
	FArenaTacticalCommand Command;

	TWeakObjectPtr<AArenaCharacter> ControllingCharacter;
};
