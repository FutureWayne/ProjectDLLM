// Copyright Ludens Studio. All Rights Reserved.


#include "Inventory/ArenaInventoryItemInstance.h"

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "Actor/ArenaGroundAreaDefinition.h"
#include "Equipment/ArenaEquipmentInstance.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagContainer.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Inventory/ArenaItemGrant.h"
#include "Inventory/InventoryFragment_GrenadeDef.h"
#include "Net/UnrealNetwork.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Weapon/ArenaHeldGrenadeComponent.h"


UArenaInventoryItemInstance::UArenaInventoryItemInstance(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}

void UArenaInventoryItemInstance::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(ThisClass, StatTags, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, ItemDef, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, CurrentGrenadeDef, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, SkillSettings, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, ConfigurationRevision, COND_OwnerOnly);
}

void UArenaInventoryItemInstance::AddStatTagStack(const FGameplayTag Tag, const int32 StackCount)
{
	StatTags.AddStack(Tag, StackCount);
}

void UArenaInventoryItemInstance::RemoveStatTagStack(const FGameplayTag Tag, const int32 StackCount)
{
	StatTags.RemoveStack(Tag, StackCount);
}

int32 UArenaInventoryItemInstance::GetStatTagStackCount(const FGameplayTag Tag) const
{
	return StatTags.GetStackCount(Tag);
}

bool UArenaInventoryItemInstance::HasStatTag(const FGameplayTag Tag) const
{
	return StatTags.ContainsTag(Tag);
}

const UArenaInventoryItemFragment* UArenaInventoryItemInstance::FindFragmentByClass(
	const TSubclassOf<UArenaInventoryItemFragment> FragmentClass) const
{
	if ((ItemDef != nullptr) && (FragmentClass != nullptr))
	{
		return GetDefault<UArenaInventoryItemDefinition>(ItemDef)->FindFragmentByClass(FragmentClass);
	}

	return nullptr;
}

void UArenaInventoryItemInstance::OnRep_ItemDef()
{
	AActor* Owner = GetTypedOuter<AActor>();
	if (const auto* Inventory = Owner ? Owner->FindComponentByClass<UArenaInventoryManagerComponent>() : nullptr)
	{
		Inventory->NotifyItemDefinitionReady(this);
	}
}

void UArenaInventoryItemInstance::OnRep_ConfigurationRevision()
{
	NotifyCombatActionChanged();
}

UArenaInventoryItemInstance* UArenaInventoryItemInstance::FindGrantedForPawn(const APawn* Pawn, FGameplayTag Slot)
{
	const AController* Controller = IsValid(Pawn) ? Pawn->GetController() : nullptr;
	const auto* Inventory = Controller && Controller->GetPawn() == Pawn ?
		Controller->FindComponentByClass<UArenaInventoryManagerComponent>() : nullptr;
	return Inventory ? Inventory->FindGrantedItem(Slot) : nullptr;
}

void UArenaInventoryItemInstance::NotifyCombatActionChanged() const
{
	const auto* Owner = GetTypedOuter<AActor>();
	if (const auto* Inventory = Owner ? Owner->FindComponentByClass<UArenaInventoryManagerComponent>() : nullptr)
	{
		Inventory->NotifyCombatActionChanged();
	}
}

void UArenaInventoryItemInstance::InitializeItem(const FArenaLoadoutChange& Change, const FArenaItemGrant& Grant)
{
	ItemDef = Change.Definition;
	CurrentGrenadeDef = Grant.Grenade;
	if (Grant.Slot == TAG_LoadoutType_Ability_MovementAbility)
	{
		SkillSettings.InitializeAs<FArenaMobilitySettings>(Change.Mobility);
	}
	else if (Grant.Slot == TAG_LoadoutType_Ability_DeploymentAbility)
	{
		SkillSettings.InitializeAs<FArenaDeploymentSettings>(Change.Deployment);
	}
	ConfigurationRevision = 1;
}

void UArenaInventoryItemInstance::MarkConfigurationChanged(AActor* Owner)
{
	ConfigurationRevision = ConfigurationRevision == MAX_uint32 ? 1 : ConfigurationRevision + 1;
	if (auto* Inventory = Owner->FindComponentByClass<UArenaInventoryManagerComponent>())
	{
		Inventory->NotifyItemConfigurationChanged(this);
	}
	Owner->ForceNetUpdate();
}

void UArenaInventoryItemInstance::NotifyGrenadeReleased(FGameplayTag CooldownSlot) const
{
	if (const UArenaEquipmentInstance* Equipment = CosmeticInstance.Get())
	{
		for (AActor* Actor : Equipment->GetSpawnedActors())
		{
			if (auto* Held = IsValid(Actor) ? Actor->FindComponentByClass<UArenaHeldGrenadeComponent>() : nullptr)
			{
				Held->TrackRelease(GrantAbilitySystem.Get(), CooldownSlot);
			}
		}
	}
}

bool UArenaInventoryItemInstance::SetCurrentGrenadeDef(const UArenaGrenadeDefinitionData* Definition)
{
	AActor* Owner = GetTypedOuter<AActor>();
	const UInventoryFragment_GrenadeDef* Fragment = FindFragmentByClass<UInventoryFragment_GrenadeDef>();
	const UArenaGrenadeDefinitionData* Base = Fragment ? Fragment->GetGrenadeDefinitionData() : nullptr;
	if (!Owner || !Owner->HasAuthority() || !IsValid(Definition) || !Definition->CanReplace(Base))
	{
		return false;
	}

	ApplyGrenadeDefinition(Definition, Owner);
	return true;
}

void UArenaInventoryItemInstance::ApplyGrenadeDefinition(const UArenaGrenadeDefinitionData* Definition, AActor* Owner)
{
	if (CurrentGrenadeDef != Definition)
	{
		CurrentGrenadeDef = Definition;
		MarkConfigurationChanged(Owner);
	}
}

template<typename T>
void UArenaInventoryItemInstance::ApplySkillSettings(const T& Settings, AActor* Owner)
{
	T& Current = SkillSettings.GetMutable<T>();
	if (Current != Settings)
	{
		Current = Settings;
		MarkConfigurationChanged(Owner);
	}
}

void UArenaInventoryItemInstance::ApplyValidatedChange(const FArenaLoadoutChange& Change, const FArenaItemGrant& Grant, AActor* Owner)
{
	if (Grant.Grenade)
	{
		ApplyGrenadeDefinition(Change.Action == EArenaLoadoutAction::Configure ? Change.Grenade : Grant.Grenade, Owner);
	}
	else if (Grant.Slot == TAG_LoadoutType_Ability_MovementAbility)
	{
		ApplySkillSettings(Change.Mobility, Owner);
	}
	else if (Grant.Slot == TAG_LoadoutType_Ability_DeploymentAbility)
	{
		ApplySkillSettings(Change.Deployment, Owner);
	}
}

bool FArenaMobilitySettings::IsValid() const
{
	return FMath::IsFinite(KickSpeedCmPerSec) && KickSpeedCmPerSec >= 0.0f &&
		FMath::IsFinite(WallJumpSpeedCmPerSec) && WallJumpSpeedCmPerSec >= 0.0f &&
		FMath::IsFinite(ReturnWindowSeconds) && ReturnWindowSeconds >= 0.0f;
}

bool FArenaDeploymentSettings::IsValid() const
{
	return FMath::IsFinite(AmbushRadiusCm) && AmbushRadiusCm >= 0.0f &&
		FMath::IsFinite(RepelSpeedCmPerSec) && RepelSpeedCmPerSec >= 0.0f &&
		ReturnAfterDrops >= 0 && (!GroundArea || ::IsValid(GroundArea));
}

template<typename T>
bool UArenaInventoryItemInstance::UpdateSkillSettings(const T& Settings)
{
	AActor* Owner = GetTypedOuter<AActor>();
	if (!Owner || !Owner->HasAuthority() || !SkillSettings.GetPtr<T>() || !Settings.IsValid())
	{
		return false;
	}
	ApplySkillSettings(Settings, Owner);
	return true;
}

bool UArenaInventoryItemInstance::SetSkillSettings(const FArenaMobilitySettings& Settings)
{
	return UpdateSkillSettings(Settings);
}

bool UArenaInventoryItemInstance::SetSkillSettings(const FArenaDeploymentSettings& Settings)
{
	return UpdateSkillSettings(Settings);
}
