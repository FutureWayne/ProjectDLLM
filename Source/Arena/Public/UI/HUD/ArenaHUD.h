// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "UI/ArenaHitFeedbackType.h"
#include "ArenaHUD.generated.h"

class UCommonActivatableWidget;
class UArenaCombatHint;
class UCooldownWidget;
class UCharacterOverlay;
class UAgentChooseWidget;
struct FWidgetControllerParams;
class UOverlayWidgetController;
class UArenaUserWidget;
class UAbilitySystemComponent;
class UAttributeSet;

/**
 * 
 */
UCLASS()
class ARENA_API AArenaHUD : public AHUD
{
	GENERATED_BODY()

public:
	void SyncCombatHintVisibility() const;
	void ShowEnemyHit(EArenaHitFeedbackType FeedbackType);

	UPROPERTY(EditDefaultsOnly, Category = "Widgets")
	TSubclassOf<UCommonActivatableWidget> OverlayWidgetClass;

	UFUNCTION(BlueprintCallable, Category = "Widgets")
	void AddOverlayWidget();

	UFUNCTION(BlueprintCallable, Category = "Widgets")
	void RemoveOverlayWidget();

protected:
	virtual void BeginPlay() override;

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(Transient)
	TObjectPtr<UCommonActivatableWidget> OverlayWidget;

private:
	UPROPERTY(Transient)
	TObjectPtr<UArenaCombatHint> CombatHint;
};
