// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "UI/ArenaActivatableWidget.h"
#include "ArenaGameMenu.generated.h"

/** A local menu may check its own data source before the opening ability commits. */
UCLASS(Abstract, Blueprintable)
class ARENA_API UArenaGameMenu : public UArenaActivatableWidget
{
	GENERATED_BODY()

public:
	/** Called on the menu class default object. Do not access live widget state here. */
	virtual bool CanOpenFor(const APlayerController* Controller) const { return true; }
};
