// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "AbilitySystem/ArenaAbilitySet.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "GameFramework/PlayerState.h"
#include "Messages/ArenaRoomChat.h"
#include "Teams/ArenaTeamAgentInterface.h"
#include "Teams/ArenaTeamInfo.h"
#include "ArenaPlayerState.generated.h"

struct FArenaVerbMessage;

DECLARE_MULTICAST_DELEGATE_OneParam(FArenaLoadoutChanged, APawn*);
class UArenaCombatSet;
class UArenaProgressionComponent;
class UArenaHealthSet;
class UArenaRoomChatSubsystem;

/**
 * 
 */
UCLASS()
class ARENA_API AArenaPlayerState : public APlayerState, public IAbilitySystemInterface, public IArenaTeamAgentInterface
{
	GENERATED_BODY()

public:
	AArenaPlayerState();
	
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void CopyProperties(APlayerState* PlayerState) override;
	virtual void SeamlessTravelTo(APlayerState* NewPlayerState) override;
	virtual void ClientInitialize(AController* C) override;

	bool CanUseRoomChat() const;

	// Implement IAbilitySystemInterface
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	UFUNCTION(BlueprintCallable, Category = "Arena|PlayerState")
	UArenaAbilitySystemComponent* GetArenaAbilitySystemComponent() const { return AbilitySystemComponent; };

	UFUNCTION(BlueprintCallable, Category = "Arena|PlayerState")
	AArenaPlayerController* GetArenaPlayerController() const;
	
	UArenaHealthSet* GetArenaHealthSet() const { return ArenaHealthSet; }

	UArenaCombatSet* GetArenaCombatSet() const { return ArenaCombatSet; }

	void AddAbilitySet(const UArenaAbilitySet* AbilitySet);

	UArenaProgressionComponent* GetProgression() const;

	/** Authority broadcasts a ready pawn after base grants, or null before teardown. */
	FArenaLoadoutChanged OnLoadoutChanged;

	/** Authority revalidates the current life after a combat slot change, outside the inventory write guard. */
	FArenaLoadoutChanged OnLoadoutEdited;

	//~IArenaTeamAgentInterface interface
	virtual void SetGenericTeamId(const FGenericTeamId& NewTeamID) override;
	virtual FGenericTeamId GetGenericTeamId() const override;
	virtual FOnArenaTeamIndexChangedDelegate* GetOnTeamIndexChangedDelegate() override;
	//~End of IArenaTeamAgentInterface interface

	/** Returns the ETeam of the team the player belongs to. */
	UFUNCTION(BlueprintCallable)
	int32 GetTeamId() const
	{
		return GenericTeamIdToInteger(MyTeamID);
	}

	/** Only the latest local request can report a conflict. Successful moves are replicated through Seats. */
	void RequestLobbySlot(int32 TeamId, int32 SlotIndex, FSimpleDelegate OnSlotTaken = FSimpleDelegate());
	void ClearLobbySlotCallback(const UObject* Listener);
	void RequestLobbyReady(bool bReady);

	/** Authority-only one-shot handoff flag set by AArenaLobbyGameMode right before seamless travel into a match. */
	void SetPreserveTeamOnNextTravel(bool bInPreserve);

	/** Returns true while this PlayerState is still carrying a lobby team waiting for SeamlessTravel CopyProperties. */
	bool IsPendingLobbyTeamPreservation() const;

	/** Authority-only query/consume helper used by UArenaTeamCreationComponent on match entry. */
	bool ConsumePreservedLobbyTeam();

	// Adds a specified number of stacks to the tag (does nothing if StackCount is below 1)
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category=Teams)
	void AddStatTagStack(FGameplayTag Tag, int32 StackCount);

	// Removes a specified number of stacks from the tag (does nothing if StackCount is below 1)
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category=Teams)
	void RemoveStatTagStack(FGameplayTag Tag, int32 StackCount);

	// Returns the stack count of the specified tag (or 0 if the tag is not present)
	UFUNCTION(BlueprintCallable, Category=Teams)
	int32 GetStatTagStackCount(FGameplayTag Tag) const;

	// Returns true if there is at least one stack of the specified tag
	UFUNCTION(BlueprintCallable, Category=Teams)
	bool HasStatTag(FGameplayTag Tag) const;

	// Send a message to just this player
	// (use only for client notifications like accolades, quest toasts, etc... that can handle being occasionally lost)
	UFUNCTION(Client, Unreliable, BlueprintCallable, Category = "Arena|PlayerState")
	void ClientBroadcastMessage(const FArenaVerbMessage Message);

protected:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UArenaAbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UArenaHealthSet> ArenaHealthSet;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UArenaCombatSet> ArenaCombatSet;
	
private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UArenaProgressionComponent> Progression;

	friend class AArenaGameMode;
	friend class AArenaLobbyGameMode;
	friend class AArenaLobbyGameState;
	friend class UArenaRoomChatSubsystem;

	UFUNCTION(Server, Reliable)
	void ServerSendRoomChat(const FString& Body);

	UFUNCTION(Client, Reliable)
	void ClientReceiveRoomChat(const FArenaRoomChatMessage& Message);

	UFUNCTION(Client, Reliable)
	void ClientRoomChatRejected(EArenaRoomChatResult Reason);

	void AnnounceRoomChatJoin();
	void BroadcastRoomChat(FArenaRoomChatMessage Message);
	UArenaRoomChatSubsystem* GetLocalChat() const;

	UPROPERTY(Replicated)
	bool bHasRoomChatSlot = false;

	FArenaRoomChatRules RoomChatRules;
	TArray<FArenaRoomChatMessage> PendingRoomChat;

	UFUNCTION(Server, Reliable)
	void ServerRequestLobbySlot(int32 TeamId, int32 SlotIndex, uint32 RequestId, uint32 CountdownGeneration);

	UFUNCTION(Server, Reliable)
	void ServerRequestLobbyReady(bool bReady, uint32 CountdownGeneration);

	UFUNCTION(Client, Reliable)
	void ClientLobbySlotTaken(uint32 RequestId);

	uint32 LobbySlotRequestId = 0;
	FSimpleDelegate LobbySlotTakenCallback;

	UFUNCTION()
	void OnRep_MyTeamID(FGenericTeamId OldTeamID);

private:
	UPROPERTY(ReplicatedUsing = OnRep_MyTeamID)
	FGenericTeamId MyTeamID;

	UPROPERTY(Replicated)
	FGameplayTagStackContainer StatTags;

	UPROPERTY()
	FOnArenaTeamIndexChangedDelegate OnTeamChangedDelegate;

	FArenaAbilitySet_GrantedHandles AbilitySetHandles;

	bool bPreserveTeamOnNextTravel = false;
	bool bHasPreservedLobbyTeam = false;
};
