// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "GameplayTagContainer.h"
#include "CommonPlayerController.h"
#include "Camera/ArenaCameraAssistInterface.h"
#include "Teams/ArenaTeamAgentInterface.h"
#include "UI/ArenaHitFeedbackType.h"
#include "ArenaPlayerController.generated.h"

struct FInputActionValue;
class UArenaInventoryManagerComponent;
class AArenaHUD;
class UArenaInputConfig;
class UInputMappingContext;
class UArenaAbilitySystemComponent;
class AArenaPlayerState;

/**
 * 
 */
UCLASS()
class ARENA_API AArenaPlayerController : public ACommonPlayerController, public IArenaTeamAgentInterface, public IArenaCameraAssistInterface
{
	GENERATED_BODY()

public:
	AArenaPlayerController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** Authority entry for the owning player's death view. */
	void BeginKillCamera(APawn* Victim, APawn* Killer);

	UFUNCTION(Client, Reliable)
	void ClientStartKillCamera(APawn* Victim, APawn* Killer);

	/** Route the confirmed hit once. Only targets with an overhead readout need the extra payload. */
	void NotifyEnemyHit(EArenaHitFeedbackType FeedbackType, AActor* Target, float HealthLost);

	UFUNCTION(Client, Unreliable)
	void ClientNotifyEnemyHit(EArenaHitFeedbackType FeedbackType);

	UFUNCTION(Client, Unreliable)
	void ClientNotifyTargetHit(EArenaHitFeedbackType FeedbackType, AActor* Target, float HealthLost);

	/*
	 * Ability Input
	 */ 
	void Input_AbilityInputTagPressed(FGameplayTag InputTag);
	void Input_AbilityInputTagReleased(FGameplayTag InputTag);

	void Input_Move(const FInputActionValue& InputActionValue);
	void Input_LookMouse(const FInputActionValue& InputActionValue);
	void Input_LookGamepad(const FInputActionValue& InputActionValue);

	UFUNCTION(BlueprintCallable, Category = "Arena|PlayerController")
	AArenaPlayerState* GetArenaPlayerState() const;

	UFUNCTION(BlueprintCallable, Category = "Arena|PlayerController")
	UArenaAbilitySystemComponent* GetArenaAbilitySystemComponent() const;

	//~ Begin IArenaTeamAgentInterface Interface
	virtual void SetGenericTeamId(const FGenericTeamId& TeamID) override;
	virtual FGenericTeamId GetGenericTeamId() const override;
	virtual FOnArenaTeamIndexChangedDelegate* GetOnTeamIndexChangedDelegate() override;
	//~ End IArenaTeamAgentInterface Interface

protected:
	//~AActor interface
	virtual void PreInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	//~End of AActor interface
	
	// ~APlayerController interface
	virtual void PreProcessInput(const float DeltaTime, const bool bGamePaused) override;
	virtual void PostProcessInput(const float DeltaTime, const bool bGamePaused) override;
	virtual void ReceivedPlayer() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void SetupInputComponent() override;
	// ~APlayerController interface

	//~AController interface
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void InitPlayerState() override;
	virtual void CleanupPlayerState() override;
	virtual void OnRep_PlayerState() override;
	//~End of AController interface

	//~IArenaCameraAssistInterface interface
	virtual void OnCameraPenetratingTarget() override;
	//~End of IArenaCameraAssistInterface interface

private:
	bool IsRoomChatOpen() const;
	void HandleLookInput(FVector2D Value, bool bGamepad);

	UPROPERTY()
	TObjectPtr<UArenaAbilitySystemComponent> ArenaAbilitySystemComponent;

	/** MappingContext */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UArenaInputConfig> InputConfig;

	UPROPERTY(Replicated, BlueprintReadOnly, VisibleAnywhere, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UArenaInventoryManagerComponent> InventoryManagerComponent;

	UPROPERTY()
	FOnArenaTeamIndexChangedDelegate OnTeamChangedDelegate;

	UPROPERTY()
	TObjectPtr<APlayerState> LastSeenPlayerState;

	bool bHideViewTargetPawnNextFrame = false;

private:
	UFUNCTION()
	void OnPlayerStateChangedTeam(UObject* TeamAgent, int32 OldTeam, int32 NewTeam);

private:
	void BroadcastOnPlayerStateChanged();

public:
	FORCEINLINE UArenaInputConfig* GetInputConfig() { return InputConfig; };
};
