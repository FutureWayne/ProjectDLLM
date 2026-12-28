// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaCombatInput.h"

#include "CommonInputSubsystem.h"
#include "CommonInputTypeEnum.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "Input/ArenaInputConfig.h"
#include "Player/ArenaPlayerController.h"

TArray<FKey> ArenaCombatInput::GetKeys(APlayerController* Player, FGameplayTag InputTag)
{
	AArenaPlayerController* Controller = Cast<AArenaPlayerController>(Player);
	const UArenaInputConfig* Config = Controller ? Controller->GetInputConfig() : nullptr;
	const UInputAction* Action = Config ? Config->FindAbilityInputActionForTag(InputTag, false) : nullptr;
	const auto* Input = Player ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer()) : nullptr;
	// Empty is meaningful: clearing a binding must not silently reactivate the default key.
	return Input && Action ? Input->QueryKeysMappedToAction(Action) : TArray<FKey>();
}

FText ArenaCombatInput::GetKeyLabel(APlayerController* Player, FGameplayTag InputTag)
{
	const TArray<FKey> Keys = GetKeys(Player, InputTag);
	const ULocalPlayer* Local = Player ? Player->GetLocalPlayer() : nullptr;
	const UCommonInputSubsystem* CommonInput = Local ? UCommonInputSubsystem::Get(Local) : nullptr;
	const bool bGamepad = CommonInput && CommonInput->GetCurrentInputType() == ECommonInputType::Gamepad;
	const FKey* Key = Keys.FindByPredicate([bGamepad](const FKey& Candidate)
	{
		return Candidate.IsValid() && Candidate.IsGamepadKey() == bGamepad;
	});
	if (!Key)
	{
		Key = Keys.FindByPredicate([](const FKey& Candidate) { return Candidate.IsValid(); });
	}
	return Key ? Key->GetDisplayName(false) : NSLOCTEXT("ArenaSettings", "Unbound", "Unbound");
}
