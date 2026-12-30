// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameplayCueNotify_Static.h"
#include "ArenaGameplayCueNotify_TalentHint.generated.h"

/** Refreshes the existing local HUD. GAS owns the cue lifetime across overlapping effects. */
UCLASS()
class ARENA_API UArenaGameplayCueNotify_TalentHint : public UGameplayCueNotify_Static
{
	GENERATED_BODY()

public:
	virtual void HandleGameplayCue(AActor* MyTarget, EGameplayCueEvent::Type EventType, const FGameplayCueParameters& Parameters) override;
};
