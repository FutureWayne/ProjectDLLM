// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Blueprint/UserWidget.h"
#include "ArenaCombatHint.generated.h"

class AArenaCharacter;
class AArenaGameState;
class AArenaPlayerState;
class AGameStateBase;
class UCommonLocalPlayer;

/** The HUD owns this observer even while there is no action to show in the viewport. */
UCLASS(Abstract, Blueprintable)
class ARENA_API UArenaCombatHint : public UUserWidget
{
	GENERATED_BODY()

public:
	void StartObserving();
	void StopObserving();
	void SetHUDVisible(bool bVisible);

protected:
	virtual void SetPlayerState(AArenaPlayerState* Player);
	virtual FText GetHint(const AArenaCharacter* Character) const;

	UFUNCTION(BlueprintNativeEvent, Category = "Arena|HUD")
	void PresentHint(const FText& Text);

	UFUNCTION()
	void Refresh();

private:
	UFUNCTION()
	void HandlePawnChanged(APawn* Previous, APawn* Current);

	UFUNCTION()
	void HandleDeath(AActor* Victim);

	void HandleGameStateChanged(AGameStateBase* NewGame);
	void HandlePlayerStateChanged(UCommonLocalPlayer* LocalPlayer, APlayerState* NewPlayer);
	void SetCharacter(AArenaCharacter* Character);

	TWeakObjectPtr<APlayerController> Controller;
	TWeakObjectPtr<UCommonLocalPlayer> Local;
	TWeakObjectPtr<AArenaCharacter> Avatar;
	TWeakObjectPtr<AArenaPlayerState> PlayerState;
	TWeakObjectPtr<AArenaGameState> Game;
	FDelegateHandle InputMethodHandle;
	FDelegateHandle BlockedHandle;
	FDelegateHandle InputBlockedHandle;
	bool bHUDVisible = true;
};
