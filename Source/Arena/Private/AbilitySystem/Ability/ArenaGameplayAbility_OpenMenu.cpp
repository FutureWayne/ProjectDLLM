// Copyright Ludens Studio. All Rights Reserved.

#include "AbilitySystem/Ability/ArenaGameplayAbility_OpenMenu.h"

#include "ArenaGameplayTags.h"
#include "CommonUIExtensions.h"
#include "GameFramework/PlayerController.h"
#include "NativeGameplayTags.h"
#include "UI/ArenaCombatUISettings.h"
#include "UI/ArenaGameMenu.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaGameplayAbility_OpenMenu)

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameMenuLayer, "UI.Layer.GameMenu");

UArenaGameplayAbility_OpenMenu::UArenaGameplayAbility_OpenMenu(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalOnly;
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	ActivationPolicy = EArenaAbilityActivationPolicy::OnInputTriggered;

	ActivationOwnedTags.AddTag(ArenaGameplayTags::Gameplay_CombatInputBlocked);
}

TSubclassOf<UArenaGameMenu> UArenaGameplayAbility_OpenMenu::ResolveMenu(const APlayerController* Player) const
{
	if (!Player || !Player->IsLocalController() || !Player->GetLocalPlayer())
	{
		return nullptr;
	}

	TSubclassOf<UArenaGameMenu> Menu = MenuClass;
	if (!Menu)
	{
		Menu = GetDefault<UArenaCombatUISettings>()->ScreenClass.LoadSynchronous();
	}
	return Menu && Menu.GetDefaultObject()->CanOpenFor(Player) ? Menu : TSubclassOf<UArenaGameMenu>();
}

bool UArenaGameplayAbility_OpenMenu::CanActivateAbility(FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	return ResolveMenu(ActorInfo->PlayerController.Get()) != nullptr;
}

void UArenaGameplayAbility_OpenMenu::ActivateAbility(FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	APlayerController* Player = ActorInfo->PlayerController.Get();
	const TSubclassOf<UArenaGameMenu> Menu = ResolveMenu(Player);
	if (!Menu || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	Screen = UCommonUIExtensions::PushContentToLayer_ForPlayer(Player->GetLocalPlayer(), TAG_GameMenuLayer, Menu);
	if (!Screen.IsValid() || !Screen->IsActivated())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	Screen->OnDeactivated().AddUObject(this, &ThisClass::HandleScreenDeactivated);
}

void UArenaGameplayAbility_OpenMenu::InputPressed(FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, FGameplayAbilityActivationInfo ActivationInfo)
{
	// A second press may reach GAS instead of the focused CommonUI widget.
	EndAbility(Handle, ActorInfo, ActivationInfo, false, false);
}

void UArenaGameplayAbility_OpenMenu::HandleScreenDeactivated()
{
	if (IsActive())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, false);
	}
}

void UArenaGameplayAbility_OpenMenu::EndAbility(FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{
	if (!IsEndAbilityValid(Handle, ActorInfo))
	{
		return;
	}

	if (UCommonActivatableWidget* ActiveScreen = Screen.Get())
	{
		ActiveScreen->OnDeactivated().RemoveAll(this);
		Screen.Reset();
		if (ActiveScreen->IsActivated())
		{
			ActiveScreen->DeactivateWidget();
		}
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
