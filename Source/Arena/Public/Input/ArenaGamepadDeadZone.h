// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "InputModifiers.h"

#include "ArenaGamepadDeadZone.generated.h"

/** Applies the local player's inner dead zone before keyboard and stick mappings are combined. */
UCLASS(NotBlueprintable, meta = (DisplayName = "Arena Gamepad Dead Zone"))
class ARENA_API UArenaGamepadDeadZone : public UInputModifier
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Settings")
	bool bLookStick = false;

protected:
	virtual FInputActionValue ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime) override;
};
