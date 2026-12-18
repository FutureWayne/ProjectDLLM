// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "Performance/ArenaPerformanceStatTypes.h"

#include "ArenaPerformanceReadout.generated.h"

class UArenaSettingsLocal;

/** One optional gameplay metric. Inactive metrics have no sampling ticker. */
UCLASS(Abstract, meta = (DisableNativeTick))
class ARENA_API UArenaPerformanceReadout : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditAnywhere, Category = "Performance")
	EArenaDisplayablePerformanceStat Stat = EArenaDisplayablePerformanceStat::ClientFPS;

	UPROPERTY(EditAnywhere, Category = "Performance")
	FText Caption;

	UFUNCTION(BlueprintImplementableEvent, Category = "Performance")
	void OnDisplayModeChanged(bool bEnabled, bool bShowText, bool bShowHistory, const FText& Label);

	UFUNCTION(BlueprintImplementableEvent, Category = "Performance")
	void OnSampleChanged(const FText& Value, bool bAvailable);

	UFUNCTION(BlueprintPure, Category = "Performance")
	float GetRecentSample(int32 SamplesAgo) const;

private:
	void RefreshMode();
	void StopSampling();
	bool Sample(float DeltaTime);
	TOptional<float> ReadMetric() const;

	TWeakObjectPtr<UArenaSettingsLocal> Settings;
	FTSTicker::FDelegateHandle SampleHandle;
	TArray<float> History;
	EArenaStatDisplayMode DisplayMode = EArenaStatDisplayMode::Hidden;
};
