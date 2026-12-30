// Copyright Ludens Studio. All Rights Reserved.

#include "AbilitySystem/ArenaGameplayCueNotify_TalentHint.h"

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "Character/ArenaCharacter.h"

void UArenaGameplayCueNotify_TalentHint::HandleGameplayCue(AActor* MyTarget, EGameplayCueEvent::Type EventType,
	const FGameplayCueParameters& Parameters)
{
	Super::HandleGameplayCue(MyTarget, EventType, Parameters);

	// WhileActive covers both a fresh application and an effect already active when the client arrived.
	if (EventType != EGameplayCueEvent::WhileActive && EventType != EGameplayCueEvent::Removed)
	{
		return;
	}

	const AArenaCharacter* Character = Cast<AArenaCharacter>(MyTarget);
	if (Character && Character->IsLocallyControlled())
	{
		if (UArenaAbilitySystemComponent* ASC = Character->GetArenaAbilitySystemComponent())
		{
			ASC->OnCombatActionChanged.Broadcast();
		}
	}
}
