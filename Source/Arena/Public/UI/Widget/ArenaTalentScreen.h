// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Engine/TimerHandle.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Player/ArenaProgressionDefinition.h"
#include "UI/ArenaGameMenu.h"
#include "UI/Widget/ArenaCombatHint.h"
#include "ArenaTalentScreen.generated.h"

class AArenaGameState;
class UArenaAbilitySystemComponent;
class UArenaHealthComponent;
class UArenaInventoryManagerComponent;
class UCommonGameDialog;
class UArenaMenuNavButton;
class UArenaProgressionComponent;
class UTextBlock;
class UImage;
struct FArenaInventoryChangeMessage;

/** The balance and talent shortcut observe the player only while their widget is mounted. */
UCLASS(Abstract, Blueprintable)
class ARENA_API UArenaProgressionHint : public UArenaCombatHint
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void SetPlayerState(AArenaPlayerState* Player) override;
	virtual FText GetHint(const AArenaCharacter* Character) const override;
	virtual void PresentHint_Implementation(const FText& Text) override;

	/** Balance and shortcut are independent. Permission can arrive after the initial balance. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|HUD")
	void PresentTalentHint(const FText& Balance, const FText& Key, const FText& Action);

private:
	TWeakObjectPtr<UUserWidget> RootLayout;
	TWeakObjectPtr<UArenaProgressionComponent> Source;
	TWeakObjectPtr<UArenaAbilitySystemComponent> ObservedASC;
	FDelegateHandle ShopHandle;
	FDelegateHandle RefundHandle;
	FDelegateHandle ActivatedHandle;
	FDelegateHandle EndedHandle;
	FTimerHandle ActivationRefresh;
};

/** Binds the authored tree to a read-only snapshot. Only the PlayerState component can approve purchases. */
UCLASS(Abstract, Blueprintable)
class ARENA_API UArenaTalentScreen : public UArenaGameMenu
{
	GENERATED_BODY()

public:
	UArenaTalentScreen(const FObjectInitializer& ObjectInitializer);
	virtual bool CanOpenFor(const APlayerController* Controller) const override;
	void CloseShop();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeDestruct() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;

	/** The WBP chooses how to distinguish purchasable, owned and unavailable nodes. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Progression")
	void PresentNode(UImage* Indicator, bool bPurchased, bool bAvailable);

private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> BalanceText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> KitText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> PrimaryKey;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SecondaryKey;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> MobilityKey;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DeploymentKey;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DetailTitle;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DetailText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> ResultText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UArenaMenuNavButton> ExitButton;

	TWeakObjectPtr<UArenaProgressionComponent> Source;
	TWeakObjectPtr<UArenaAbilitySystemComponent> ObservedASC;
	TWeakObjectPtr<UArenaHealthComponent> ObservedHealth;
	TWeakObjectPtr<AArenaGameState> ObservedGame;
	TWeakObjectPtr<APlayerController> ObservedController;
	TWeakObjectPtr<UArenaInventoryManagerComponent> ObservedInventory;
	FGameplayMessageListenerHandle InventoryListener;
	FTimerHandle InventoryRefresh;
	FDelegateHandle ShopHandle;
	FDelegateHandle InputHandle;
	FDelegateHandle InputMethodHandle;
	TWeakObjectPtr<UCommonGameDialog> Dialog;
	TWeakObjectPtr<UArenaMenuNavButton> FocusTarget;
	TMap<FName, TWeakObjectPtr<UArenaMenuNavButton>> Buttons;
	FName Selected;
	FName Confirming;
	FName Pending;

	UFUNCTION()
	void Refresh();

	void Inspect(FName Id);
	void SelectNode(FName Id);
	void ReceiveResult(FName Id, EArenaPurchaseResult Result);
	void HandleInventoryChanged(FGameplayTag Channel, const FArenaInventoryChangeMessage& Message);
	void CloseConfirmation();
	void UnbindSource();

	UFUNCTION()
	void HandlePawnChanged(APawn* Previous, APawn* Current);

	UFUNCTION()
	void HandleDeath(AActor* Victim);
};
