// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Character/ArenaCharacter.h"
#include "GameFramework/GameMode.h"
#include "ArenaReturningShurikenTestTypes.generated.h"

/** Real character input and ownership with no default match abilities or level dependencies. */
UCLASS(Transient, NotBlueprintable)
class AArenaShurikenTestCharacter : public AArenaCharacter
{
	GENERATED_BODY()

protected:
	virtual void PostInitializeComponents() override;
};

UCLASS(Transient)
class AArenaShurikenTestGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	AArenaShurikenTestGameMode();
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
};
