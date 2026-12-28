// Copyright Ludens Studio. All Rights Reserved.

#include "UI/Widget/ArenaCombatHint.h"

#include "AbilitySystem/Ability/ArenaGameplayAbility_Dash.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "ArenaGameplayTags.h"
#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "CommonInputSubsystem.h"
#include "CommonInputTypeEnum.h"
#include "CommonLocalPlayer.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "GameState/ArenaGameState.h"
#include "Inventory/ArenaShurikenItemInstance.h"
#include "Inventory/ArenaTacticalGrenadeItemInstance.h"
#include "Player/ArenaPlayerState.h"
#include "UI/ArenaCombatInput.h"

#define LOCTEXT_NAMESPACE "ArenaCombatHint"

void UArenaCombatHint::StartObserving()
{
	StopObserving();
	APlayerController* Player = GetOwningPlayer();
	if (!Player || !Player->GetLocalPlayer())
	{
		return;
	}

	Controller = Player;
	if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer()))
	{
		Input->ControlMappingsRebuiltDelegate.AddUniqueDynamic(this, &ThisClass::Refresh);
	}
	if (auto* CommonInput = UCommonInputSubsystem::Get(Player->GetLocalPlayer()))
	{
		InputMethodHandle = CommonInput->OnInputMethodChangedNative.AddWeakLambda(this, [this](ECommonInputType) { Refresh(); });
	}
	Local = Cast<UCommonLocalPlayer>(Player->GetLocalPlayer());
	if (Local.IsValid())
	{
		Local->OnPlayerStateSet.AddUObject(this, &ThisClass::HandlePlayerStateChanged);
	}
	Player->OnPossessedPawnChanged.AddUniqueDynamic(this, &ThisClass::HandlePawnChanged);
	GetWorld()->GameStateSetEvent.AddUObject(this, &ThisClass::HandleGameStateChanged);
	SetPlayerState(Player->GetPlayerState<AArenaPlayerState>());
	SetCharacter(Player->GetPawn<AArenaCharacter>());
	HandleGameStateChanged(GetWorld()->GetGameState());
}

void UArenaCombatHint::StopObserving()
{
	if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetOwningLocalPlayer()))
	{
		Input->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &ThisClass::Refresh);
	}
	if (auto* CommonInput = UCommonInputSubsystem::Get(GetOwningLocalPlayer()))
	{
		CommonInput->OnInputMethodChangedNative.Remove(InputMethodHandle);
	}
	InputMethodHandle.Reset();
	if (Local.IsValid())
	{
		Local->OnPlayerStateSet.RemoveAll(this);
	}
	Local.Reset();
	if (Controller.IsValid())
	{
		Controller->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::HandlePawnChanged);
	}
	Controller.Reset();
	if (UWorld* World = GetWorld())
	{
		World->GameStateSetEvent.RemoveAll(this);
	}
	SetPlayerState(nullptr);
	SetCharacter(nullptr);
	HandleGameStateChanged(nullptr);
}

void UArenaCombatHint::HandleGameStateChanged(AGameStateBase* NewGame)
{
	if (Game.IsValid())
	{
		Game->OnMatchFinaleStageChanged.RemoveAll(this);
	}
	Game = Cast<AArenaGameState>(NewGame);
	if (Game.IsValid())
	{
		Game->OnMatchFinaleStageChanged.AddWeakLambda(this, [this](EArenaMatchFinaleStage, EArenaMatchFinaleStage)
		{
			Refresh();
		});
		if (!Game->HasLocalPlayPhaseStarted())
		{
			Game->WhenLocalPlayPhaseStarts(FSimpleDelegate::CreateUObject(this, &ThisClass::Refresh));
		}
	}
	Refresh();
}

void UArenaCombatHint::HandlePlayerStateChanged(UCommonLocalPlayer* LocalPlayer, APlayerState* NewPlayer)
{
	if (!Controller.IsValid() || Controller->GetPlayerState<APlayerState>() != NewPlayer)
	{
		return;
	}

	SetPlayerState(Cast<AArenaPlayerState>(NewPlayer));
	Refresh();
}

void UArenaCombatHint::SetPlayerState(AArenaPlayerState* Player)
{
	if (PlayerState.IsValid())
	{
		auto* ASC = PlayerState->GetArenaAbilitySystemComponent();
		ASC->OnCombatActionChanged.RemoveAll(this);
		ASC->UnregisterGameplayTagEvent(BlockedHandle, ArenaGameplayTags::Gameplay_CombatInputBlocked);
		ASC->UnregisterGameplayTagEvent(InputBlockedHandle, TAG_Gameplay_AbilityInputBlocked);
	}
	BlockedHandle.Reset();
	InputBlockedHandle.Reset();
	PlayerState = Player;
	if (Player)
	{
		auto* ASC = Player->GetArenaAbilitySystemComponent();
		ASC->OnCombatActionChanged.AddUObject(this, &ThisClass::Refresh);
		const auto RefreshHint = [this](FGameplayTag, int32) { Refresh(); };
		BlockedHandle = ASC->RegisterGameplayTagEvent(ArenaGameplayTags::Gameplay_CombatInputBlocked).AddWeakLambda(this, RefreshHint);
		InputBlockedHandle = ASC->RegisterGameplayTagEvent(TAG_Gameplay_AbilityInputBlocked).AddWeakLambda(this, RefreshHint);
	}
}

void UArenaCombatHint::HandlePawnChanged(APawn* Previous, APawn* Current)
{
	SetCharacter(Cast<AArenaCharacter>(Current));
	Refresh();
}

void UArenaCombatHint::SetCharacter(AArenaCharacter* Character)
{
	if (Avatar.IsValid())
	{
		if (UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Avatar.Get()))
		{
			Health->OnDeathStarted.RemoveDynamic(this, &ThisClass::HandleDeath);
		}
	}
	Avatar = Character;
	if (Character)
	{
		if (UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Character))
		{
			Health->OnDeathStarted.AddUniqueDynamic(this, &ThisClass::HandleDeath);
		}
	}
}

void UArenaCombatHint::HandleDeath(AActor* Victim)
{
	Refresh();
}

void UArenaCombatHint::SetHUDVisible(bool bVisible)
{
	if (bHUDVisible != bVisible)
	{
		bHUDVisible = bVisible;
		Refresh();
	}
}

void UArenaCombatHint::Refresh()
{
	const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Avatar.Get());
	const UArenaAbilitySystemComponent* ASC = PlayerState.IsValid() ? PlayerState->GetArenaAbilitySystemComponent() : nullptr;
	const bool bFinale = Game.IsValid() && (Game->GetMatchFinaleData().bActive || Game->GetMatchFinaleStage() != EArenaMatchFinaleStage::None);
	FText Message;
	if (bHUDVisible && Controller.IsValid() && Controller->GetPawn() == Avatar.Get() && Health && !Health->IsDeadOrDying() &&
		!bFinale && GetWorld() && !GetWorld()->IsInSeamlessTravel() && ASC &&
		!ASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_CombatInputBlocked) &&
		!ASC->HasMatchingGameplayTag(TAG_Gameplay_AbilityInputBlocked))
	{
		Message = GetHint(Avatar.Get());
	}

	if (Message.IsEmpty())
	{
		if (IsInViewport())
		{
			RemoveFromParent();
		}
		return;
	}

	if (!IsInViewport() && !AddToPlayerScreen(-1))
	{
		return;
	}
	PresentHint(Message);
}

void UArenaCombatHint::PresentHint_Implementation(const FText& Text)
{
}

FText UArenaCombatHint::GetHint(const AArenaCharacter* Character) const
{
	if (UArenaGameplayAbility_Dash::CanReturnFromDash(Character))
	{
		return FText::Format(LOCTEXT("DashAgain", "Press {0} again to return"),
			ArenaCombatInput::GetKeyLabel(Controller.Get(), ArenaGameplayTags::InputTag_Mobility));
	}

	// Prioritize the short return window and the live fuse over a persistent blade command.
	if (const auto* Secondary = UArenaTacticalGrenadeItemInstance::Find(Character))
	{
		const FArenaTacticalCommand& Command = Secondary->GetCommand();
		if (IsValid(Command.Target))
		{
			if (Command.Action == EArenaTacticalAction::Suspend)
			{
				return FText::Format(LOCTEXT("SuspendNow", "{0}  Suspend grenade"),
					ArenaCombatInput::GetKeyLabel(Controller.Get(), ArenaGameplayTags::InputTag_GrenadeSpecial));
			}
			if (Command.Action == EArenaTacticalAction::Detonate)
			{
				return FText::Format(LOCTEXT("DetonateNow", "{0}  Detonate early"),
					ArenaCombatInput::GetKeyLabel(Controller.Get(), ArenaGameplayTags::InputTag_GrenadeSpecial));
			}
		}
	}

	if (const auto* Primary = UArenaShurikenItemInstance::Find(Character))
	{
		const EArenaBladeAction Action = Primary->GetCommand().Action;
		if (Action == EArenaBladeAction::Recall)
		{
			return FText::Format(LOCTEXT("RecallNow", "{0}  Recall shuriken"),
				ArenaCombatInput::GetKeyLabel(Controller.Get(), ArenaGameplayTags::InputTag_GrenadePrimary));
		}
		if (Action == EArenaBladeAction::Bonus)
		{
			return FText::Format(LOCTEXT("BonusNow", "{0}  Throw an extra shuriken"),
				ArenaCombatInput::GetKeyLabel(Controller.Get(), ArenaGameplayTags::InputTag_GrenadePrimary));
		}
	}
	return FText::GetEmpty();
}

#undef LOCTEXT_NAMESPACE
