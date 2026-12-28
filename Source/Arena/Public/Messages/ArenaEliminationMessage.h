// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "NativeGameplayTags.h"
#include "UObject/ObjectPtr.h"
#include "ArenaEliminationMessage.generated.h"

class AActor;
class AArenaPlayerState;
class APawn;
struct FGameplayEffectSpec;

ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Arena_Elimination_Settled);

/** Server-local result captured before the death ability can detach the victim. */
USTRUCT()
struct ARENA_API FArenaEliminationMessage
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<APawn> Victim = nullptr;

	UPROPERTY()
	TObjectPtr<AArenaPlayerState> VictimState = nullptr;

	/** Only a valid enemy kill is credited. Other deaths still end the victim's life. */
	UPROPERTY()
	TObjectPtr<AArenaPlayerState> Killer = nullptr;

	static void Publish(APawn* VictimPawn, AActor* DamageInstigator, const FGameplayEffectSpec& Damage);
};
