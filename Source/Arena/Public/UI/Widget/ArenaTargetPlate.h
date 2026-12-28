// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "UI/IndicatorSystem/IActorIndicatorWidget.h"
#include "UI/Widget/ArenaHealthBarWidget.h"
#include "ArenaTargetPlate.generated.h"

class UAsyncAction_ObserveTeam;

/** A pooled nameplate. The indicated pawn owns the health and team, the viewer owns hit confirmations. */
UCLASS(Abstract, Blueprintable)
class ARENA_API UArenaTargetPlate : public UArenaHealthBarWidget, public IIndicatorWidgetInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Arena|UI|Indicators")
	static TSoftClassPtr<UUserWidget> SelectNameplate(const APawn* Target, TSoftClassPtr<UUserWidget> DefaultClass);

	UFUNCTION(BlueprintPure, Category = "Arena|UI|Indicators")
	static bool UsesTargetPlate(const AActor* Target);

	static void ShowConfirmedDamage(APlayerController* Viewer, const AActor* Target, float HealthLost);

	virtual void BindIndicator_Implementation(UIndicatorDescriptor* Indicator) override;
	virtual void UnbindIndicator_Implementation(const UIndicatorDescriptor* Indicator) override;

protected:
	virtual void BindHealthSource() override;
	virtual void NativeDestruct() override;
	virtual void InitializeHealthbarVisuals_Implementation(float Health, float NormalizedHealth) override;
	virtual void PresentHealthbarChange_Implementation(float OldHealth, float NewHealth, float OldNormalizedHealth,
		float NewNormalizedHealth, bool bHealing, bool bOutOfHealth) override;

	/** Local context for a cluster of targets. The widget supplies the proximity window and response. */
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Arena|UI|Indicators")
	void QuerySightline(FVector2D GroupRadius, int32& ForegroundCount, bool& bNearbyHit) const;

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|UI|Indicators")
	void ResetTarget();

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|UI|Indicators")
	void SetTargetTeam(int32 TeamId);

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|UI|Indicators")
	void SetTargetHealth(const FText& Callsign, const FText& Remaining, float Fraction, bool bAlive);

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|UI|Indicators")
	void ShowDamageNumber(const FText& Amount);

private:
	void StopObservingTarget();
	void UpdateReading(float Health, float NormalizedHealth);

	UFUNCTION()
	void HandleTeamChanged(bool bTeamSet, int32 TeamId);

	UPROPERTY(Transient)
	TObjectPtr<UAsyncAction_ObserveTeam> TeamObserver;

	TWeakObjectPtr<UIndicatorDescriptor> BoundIndicator;
};
