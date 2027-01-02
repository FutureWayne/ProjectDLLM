// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Inventory/ArenaSkillSettings.h"
#include "StructUtils/InstancedStruct.h"
#include "System/GameplayTagStack.h"
#include "AbilitySystem/ArenaAbilitySet.h"

#include "ArenaInventoryItemInstance.generated.h"

class UArenaEquipmentInstance;
class UArenaGrenadeDefinitionData;
class UArenaInventoryManagerComponent;
class UInventoryFragment_AddAbilitySet;
class UInventoryFragment_EquippableItem;
struct FArenaLoadoutChange;
struct FArenaItemGrant;
class UArenaInventoryItemFragment;
class UArenaInventoryItemDefinition;
struct FGameplayTag;
/**
 * 
 */
UCLASS(BlueprintType)
class ARENA_API UArenaInventoryItemInstance : public UObject
{
	GENERATED_BODY()
	
public:
	UArenaInventoryItemInstance(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	
	// ~UObject interface
	virtual bool IsSupportedForNetworking() const override { return true; }
	// ~End of UObject interface

	// Adds a specified number of stacks to the tag (does nothing if StackCount is below 1)
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category=Inventory)
	void AddStatTagStack(FGameplayTag Tag, int32 StackCount);

	// Removes a specified number of stacks from the tag (does nothing if StackCount is below 1)
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category= Inventory)
	void RemoveStatTagStack(FGameplayTag Tag, int32 StackCount);

	// Returns the stack count of the specified tag (or 0 if the tag is not present)
	UFUNCTION(BlueprintCallable, Category=Inventory)
	int32 GetStatTagStackCount(FGameplayTag Tag) const;

	// Returns true if there is at least one stack of the specified tag
	UFUNCTION(BlueprintCallable, Category=Inventory)
	bool HasStatTag(FGameplayTag Tag) const;

	UFUNCTION(BlueprintCallable, Category=Inventory)
	TSubclassOf<UArenaInventoryItemDefinition> GetItemDef() const
	{
		return ItemDef;
	}

	/** Owner-only reference. A missing value on the client means the loadout is not ready yet. */
	const UArenaGrenadeDefinitionData* GetCurrentGrenadeDef() const { return CurrentGrenadeDef; }
	bool SetCurrentGrenadeDef(const UArenaGrenadeDefinitionData* Definition);

	/** Forward a successful throw or an inherited cooldown to the optional hand attachment. */
	void NotifyGrenadeReleased(FGameplayTag CooldownSlot) const;

	/** A zero revision means the owner is still waiting for the initial item configuration. */
	uint32 GetConfigurationRevision() const { return ConfigurationRevision; }

	template<typename T>
	const T* GetSkillSettings() const
	{
		return SkillSettings.GetPtr<T>();
	}

	bool SetSkillSettings(const FArenaMobilitySettings& Settings);
	bool SetSkillSettings(const FArenaDeploymentSettings& Settings);

	UFUNCTION(BlueprintCallable, BlueprintPure=false, meta=(DeterminesOutputType=FragmentClass))
	const UArenaInventoryItemFragment* FindFragmentByClass(TSubclassOf<UArenaInventoryItemFragment> FragmentClass) const;

	template <typename ResultClass>
	const ResultClass* FindFragmentByClass() const
	{
		return (ResultClass*)(FindFragmentByClass(ResultClass::StaticClass()));
	}

	UFUNCTION(BlueprintCallable, Category=Inventory)
	FArenaAbilitySet_GrantedHandles& GetGrantedHandles() { return GrantedHandles; }

protected:
	static UArenaInventoryItemInstance* FindGrantedForPawn(const APawn* Pawn, FGameplayTag Slot);
	void NotifyCombatActionChanged() const;

private:
	virtual void OnGranted(APawn* Pawn) {}
	virtual void OnRemoved() {}
	virtual void OnConfigurationReset() {}

	void InitializeItem(const FArenaLoadoutChange& Change, const FArenaItemGrant& Grant);
	void MarkConfigurationChanged(AActor* Owner);

	template<typename T>
	bool UpdateSkillSettings(const T& Settings);

	void ApplyValidatedChange(const FArenaLoadoutChange& Change, const FArenaItemGrant& Grant, AActor* Owner);
	void ApplyGrenadeDefinition(const UArenaGrenadeDefinitionData* Definition, AActor* Owner);

	template<typename T>
	void ApplySkillSettings(const T& Settings, AActor* Owner);

	friend class UArenaInventoryManagerComponent;
	friend class UInventoryFragment_AddAbilitySet;
	friend class UInventoryFragment_EquippableItem;

	TWeakObjectPtr<UArenaAbilitySystemComponent> GrantAbilitySystem;
	TWeakObjectPtr<UArenaEquipmentInstance> CosmeticInstance;
	
private:
	UPROPERTY(Replicated)
	FGameplayTagStackContainer StatTags;

	UPROPERTY(ReplicatedUsing = OnRep_ItemDef)
	TSubclassOf<UArenaInventoryItemDefinition> ItemDef;

	UFUNCTION()
	void OnRep_ItemDef();

	UPROPERTY(Replicated)
	TObjectPtr<const UArenaGrenadeDefinitionData> CurrentGrenadeDef;

	/** The item's slot selects one settings type. Grenades and non-skill items leave this empty. */
	UPROPERTY(Replicated)
	FInstancedStruct SkillSettings;

	UFUNCTION()
	void OnRep_ConfigurationRevision();

	UPROPERTY(ReplicatedUsing = OnRep_ConfigurationRevision)
	uint32 ConfigurationRevision = 0;

	UPROPERTY()
	FArenaAbilitySet_GrantedHandles GrantedHandles;
};
