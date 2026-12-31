// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Blueprint/UserWidget.h"
#include "ArenaPreparationWidget.generated.h"

/** Read the same server deadline as the HUD. The widget owns the final countdown animation. */
UCLASS(Abstract)
class ARENA_API UArenaPreparationWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;

	/** Initial snapshot and subsequent changes. Zero clears the countdown even if cue removal arrives later. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Preparation")
	void OnPreparationSecondChanged(int32 SecondsRemaining);

private:
	void RefreshCountdown();

	int32 LastSeconds = INDEX_NONE;
};
