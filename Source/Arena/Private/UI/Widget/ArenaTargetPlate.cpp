// Copyright Ludens Studio. All Rights Reserved.

#include "UI/Widget/ArenaTargetPlate.h"

#include "Character/ArenaCharacter.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Teams/AsyncAction_ObserveTeam.h"
#include "UI/IndicatorSystem/ArenaIndicatorManagerComponent.h"
#include "UI/IndicatorSystem/IndicatorDescriptor.h"

TSoftClassPtr<UUserWidget> UArenaTargetPlate::SelectNameplate(const APawn* Target, TSoftClassPtr<UUserWidget> DefaultClass)
{
	const AArenaCharacter* Character = Cast<AArenaCharacter>(Target);
	if (Character && Character->GetTargetPlateClass())
	{
		return TSoftClassPtr<UUserWidget>(Character->GetTargetPlateClass().Get());
	}
	return DefaultClass;
}

bool UArenaTargetPlate::UsesTargetPlate(const AActor* Target)
{
	const AArenaCharacter* Character = Cast<AArenaCharacter>(Target);
	return Character && Character->GetTargetPlateClass();
}

void UArenaTargetPlate::ShowConfirmedDamage(APlayerController* Viewer, const AActor* Target, float HealthLost)
{
	const auto* Manager = UArenaIndicatorManagerComponent::GetComponent(Viewer);
	if (!Manager || !IsValid(Target) || HealthLost <= 0.0f)
	{
		return;
	}

	// Match the exact pawn, never a player state recycled by a later life.
	for (UIndicatorDescriptor* Descriptor : Manager->GetIndicators())
	{
		if (IsValid(Descriptor) && Descriptor->GetDataObject() == Target)
		{
			auto* Plate = Cast<UArenaTargetPlate>(Descriptor->GetWidget());
			if (Plate && Plate->BoundIndicator == Descriptor && Plate->IsConstructed())
			{
				Plate->ShowDamageNumber(FText::AsNumber(-HealthLost));
				return;
			}
		}
	}
}

void UArenaTargetPlate::QuerySightline(FVector2D GroupRadius, int32& ForegroundCount, bool& bNearbyHit) const
{
	ForegroundCount = 0;
	bNearbyHit = false;
	const auto* Manager = BoundIndicator.IsValid() ? BoundIndicator->GetIndicatorManagerComponent() : nullptr;
	if (!Manager || !BoundIndicator->GetProjectedAnchor().IsSet())
	{
		return;
	}

	// Use the same projection pass for all targets. Slate may tick siblings at different times.
	const FVector2D Anchor = BoundIndicator->GetProjectedAnchor().GetValue();
	const bool bUnderFire = IsAnyAnimationPlaying();
	for (const UIndicatorDescriptor* Other : Manager->GetIndicators())
	{
		const auto* Plate = Other ? Cast<UArenaTargetPlate>(Other->GetWidget()) : nullptr;
		if (!Plate || Plate == this || !Plate->IsVisible() || !Other->GetProjectedAnchor().IsSet())
		{
			continue;
		}

		const FVector2D Delta = Other->GetProjectedAnchor().GetValue() - Anchor;
		if (FMath::Abs(Delta.X) >= GroupRadius.X || FMath::Abs(Delta.Y) >= GroupRadius.Y)
		{
			continue;
		}

		const bool bOtherHit = Plate->IsAnyAnimationPlaying();
		if (bOtherHit != bUnderFire)
		{
			bNearbyHit |= bOtherHit;
			continue;
		}
		if (Delta.Y > 0.0 || (Delta.Y == 0.0 && Other->GetUniqueID() < BoundIndicator->GetUniqueID()))
		{
			++ForegroundCount;
		}
	}
}

void UArenaTargetPlate::BindIndicator_Implementation(UIndicatorDescriptor* Indicator)
{
	BoundIndicator = Indicator;
	// The canvas may bind either side of TakeWidget, especially on pool reuse.
	if (IsConstructed())
	{
		BindHealthSource();
	}
}

void UArenaTargetPlate::UnbindIndicator_Implementation(const UIndicatorDescriptor* Indicator)
{
	if (BoundIndicator.Get() == Indicator)
	{
		StopObservingTarget();
		UnbindHealthSource();
		BoundIndicator.Reset();
	}
}

void UArenaTargetPlate::BindHealthSource()
{
	StopObservingTarget();
	APawn* Target = BoundIndicator.IsValid() ? Cast<APawn>(BoundIndicator->GetDataObject()) : nullptr;
	if (Target)
	{
		TeamObserver = UAsyncAction_ObserveTeam::ObserveTeam(Target);
		if (TeamObserver)
		{
			TeamObserver->OnTeamChanged.AddDynamic(this, &ThisClass::HandleTeamChanged);
			TeamObserver->Activate();
		}
	}
	SetHealthSource(Target);
}

void UArenaTargetPlate::StopObservingTarget()
{
	if (TeamObserver)
	{
		TeamObserver->OnTeamChanged.RemoveDynamic(this, &ThisClass::HandleTeamChanged);
		TeamObserver->Cancel();
		TeamObserver = nullptr;
	}
	ResetTarget();
}

void UArenaTargetPlate::NativeDestruct()
{
	StopObservingTarget();
	Super::NativeDestruct();
}

void UArenaTargetPlate::HandleTeamChanged(bool bTeamSet, int32 TeamId)
{
	SetTargetTeam(bTeamSet ? TeamId : INDEX_NONE);
}

void UArenaTargetPlate::InitializeHealthbarVisuals_Implementation(float Health, float NormalizedHealth)
{
	UpdateReading(Health, NormalizedHealth);
}

void UArenaTargetPlate::PresentHealthbarChange_Implementation(float OldHealth, float NewHealth, float OldNormalizedHealth,
	float NewNormalizedHealth, bool bHealing, bool bOutOfHealth)
{
	UpdateReading(NewHealth, NewNormalizedHealth);
}

void UArenaTargetPlate::UpdateReading(float Health, float NormalizedHealth)
{
	const APawn* Target = BoundIndicator.IsValid() ? Cast<APawn>(BoundIndicator->GetDataObject()) : nullptr;
	const APlayerState* State = Target ? Target->GetPlayerState() : nullptr;
	const FText Callsign = State ? FText::AsCultureInvariant(State->GetPlayerName()) : FText::GetEmpty();
	SetTargetHealth(Callsign, FText::AsNumber(Health), NormalizedHealth, Health > 0.0f);
}
