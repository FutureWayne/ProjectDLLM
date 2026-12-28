// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameplayTagContainer.h"
#include "InputCoreTypes.h"

class APlayerController;

namespace ArenaCombatInput
{
	/** Use the same active local mappings for menu input and the HUD. */
	TArray<FKey> GetKeys(APlayerController* Player, FGameplayTag InputTag);
	FText GetKeyLabel(APlayerController* Player, FGameplayTag InputTag);
}
