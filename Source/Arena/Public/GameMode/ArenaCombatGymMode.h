// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "ActiveGameplayEffectHandle.h"
#include "GameMode/TeamsGameMode.h"
#include "ArenaCombatGymMode.generated.h"

class UArenaGamePhaseAbility;
class UGameplayEffect;

/** Cooperative, untimed training with the same combat and loadout data as team deathmatch. */
UCLASS()
class ARENA_API AArenaCombatGymMode : public ATeamsGameMode
{
	GENERATED_BODY()

public:
	AArenaCombatGymMode();

	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual void GenericPlayerInitialization(AController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;

	UPROPERTY(EditDefaultsOnly, Category = "Combat Gym")
	TSubclassOf<UArenaGamePhaseAbility> PlayingPhase;

	UPROPERTY(EditDefaultsOnly, Category = "Combat Gym")
	TSubclassOf<AArenaCharacter> TargetClass;

	/** Grants the training shopping tag without respawn chamber protection. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat Gym")
	TSubclassOf<UGameplayEffect> TrainingShopEffect;

protected:
	virtual void BeginPlay() override;
	virtual void HandleMatchHasStarted() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandlePawnChanged(APawn* OldPawn, APawn* NewPawn);

	UFUNCTION()
	void RemoveTrainingShopEffect(AActor* Avatar);

	TMap<TWeakObjectPtr<AActor>, FActiveGameplayEffectHandle> TrainingEffects;
};
