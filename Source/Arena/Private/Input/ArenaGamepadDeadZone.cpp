// Copyright Ludens Studio. All Rights Reserved.

#include "Input/ArenaGamepadDeadZone.h"

#include "EnhancedPlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "Player/ArenaLocalPlayer.h"
#include "Settings/ArenaSettingsShared.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaGamepadDeadZone)

FInputActionValue UArenaGamepadDeadZone::ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime)
{
	if (CurrentValue.GetValueType() != EInputActionValueType::Axis2D)
	{
		return CurrentValue;
	}

	const APlayerController* Controller = PlayerInput ? PlayerInput->GetTypedOuter<APlayerController>() : nullptr;
	const UArenaLocalPlayer* Player = Controller ? Cast<UArenaLocalPlayer>(Controller->GetLocalPlayer()) : nullptr;
	if (!Player)
	{
		// A preview or non-local input has no player's dead zone to apply.
		return CurrentValue;
	}

	const UArenaSettingsShared* Settings = Player->GetSharedSettings();
	const float Threshold = bLookStick ? Settings->GetGamepadLookStickDeadZone() : Settings->GetGamepadMoveStickDeadZone();
	const FVector2D Input = CurrentValue.Get<FVector2D>();
	const double Magnitude = Input.Size();
	const double InnerRadius = FMath::Clamp(Threshold, 0.0f, 0.95f);
	if (Magnitude <= InnerRadius)
	{
		return FInputActionValue(FVector2D::ZeroVector);
	}

	const double Strength = (FMath::Min(Magnitude, 1.0) - InnerRadius) / (1.0 - InnerRadius);
	return FInputActionValue(Input * (Strength / Magnitude));
}
