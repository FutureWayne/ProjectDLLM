// Copyright Ludens Studio. All Rights Reserved.


#include "AbilitySystem/ArenaHealthSet.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Engine/World.h"
#include "GameState/ArenaGameState.h"
#include "Messages/ArenaVerbMessageHelpers.h"
#include "Player/ArenaPlayerState.h"
#include "GameplayEffectExtension.h"
#include "Player/ArenaPlayerController.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "ArenaGameplayTags.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Messages/ArenaVerbMessage.h"
#include "Net/UnrealNetwork.h"

UE_DEFINE_GAMEPLAY_TAG(TAG_Gameplay_Damage, "Gameplay.Damage");
UE_DEFINE_GAMEPLAY_TAG(TAG_Gameplay_DamageImmunity, "Gameplay.DamageImmunity");
UE_DEFINE_GAMEPLAY_TAG(TAG_Gameplay_DamageSelfDestruct, "Gameplay.Damage.SelfDestruct");
UE_DEFINE_GAMEPLAY_TAG(TAG_Gameplay_DamageFromEnemy, "Gameplay.Damage.FromEnemy");
UE_DEFINE_GAMEPLAY_TAG(TAG_Gameplay_DamageFromAlly, "Gameplay.Damage.FromAlly");
UE_DEFINE_GAMEPLAY_TAG(TAG_Gameplay_FellOutOfWorld, "Gameplay.Damage.FellOutOfWorld");
UE_DEFINE_GAMEPLAY_TAG(TAG_Arena_Damage_Message, "Arena.Damage.Message");

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaHealthSet)

namespace ArenaHealth
{
	// Count the confirmed hit on the server, even if its owner has already respawned or has no local controller.
	void RecordDirectHit(UWorld* World, AActor* Instigator, AActor* Target)
	{
		const AArenaGameState* Game = World ? World->GetGameState<AArenaGameState>() : nullptr;
		const UArenaGamePhaseSubsystem* Phases = UWorld::GetSubsystem<UArenaGamePhaseSubsystem>(World);
		if (!Game || World->bIsTearingDown || World->IsInSeamlessTravel() ||
			Game->GetMatchFinaleData().bActive || Game->GetMatchFinaleStage() != EArenaMatchFinaleStage::None ||
			!Phases || !Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))))
		{
			return;
		}

		AArenaPlayerState* Source = Cast<AArenaPlayerState>(UArenaVerbMessageHelpers::GetPlayerStateFromObject(Instigator));
		const AArenaPlayerState* Victim = Cast<AArenaPlayerState>(UArenaVerbMessageHelpers::GetPlayerStateFromObject(Target));
		const UArenaTeamSubsystem* Teams = World->GetSubsystem<UArenaTeamSubsystem>();
		if (IsValid(Source) && IsValid(Victim) && Source->GetWorld() == World && Teams &&
			Teams->CompareTeams(Source, Victim) == EArenaTeamComparison::DifferentTeams)
		{
			Source->AddStatTagStack(FGameplayTag::RequestGameplayTag(TEXT("Score.DirectHit")), 1);
		}
	}
}

UArenaHealthSet::UArenaHealthSet()
	: Health(100.0f)
	, MaxHealth(100.0f)
{
	bOutOfHealth = false;
	MaxHealthBeforeAttributeChange = 0.0f;
	HealthBeforeAttributeChange = 0.0f;
}

void UArenaHealthSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UArenaHealthSet, Health, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UArenaHealthSet, MaxHealth, COND_None, REPNOTIFY_Always);
}

void UArenaHealthSet::OnRep_Health(const FGameplayAttributeData& OldHealth)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UArenaHealthSet, Health, OldHealth);

	const float CurrentHealth = GetHealth();
	const float EstimatedMagnitude = CurrentHealth - OldHealth.GetCurrentValue();

	OnHealthChanged.Broadcast(nullptr, nullptr, nullptr, EstimatedMagnitude, OldHealth.GetCurrentValue(), CurrentHealth);

	if (!bOutOfHealth && (CurrentHealth <= 0.0f))
	{
		OnOutOfHealth.Broadcast(nullptr, nullptr, nullptr, EstimatedMagnitude, OldHealth.GetCurrentValue(), CurrentHealth);
		bOutOfHealth = true;
	}
	
	bOutOfHealth = (CurrentHealth <= 0.0f);
}

void UArenaHealthSet::OnRep_MaxHealth(const FGameplayAttributeData& OldMaxHealth)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UArenaHealthSet, MaxHealth, OldMaxHealth);

	OnMaxHealthChanged.Broadcast(nullptr, nullptr, nullptr, 0.0f, OldMaxHealth.GetCurrentValue(), GetMaxHealth());
}

bool UArenaHealthSet::PreGameplayEffectExecute(FGameplayEffectModCallbackData& Data)
{
	if (!Super::PreGameplayEffectExecute(Data))
	{
		return false;
	}

	// Handle modifying incoming normal damage
	if (Data.EvaluatedData.Attribute == GetDamageAttribute())
	{
		if (Data.EvaluatedData.Magnitude > 0.0f)
		{
			const bool bIsDamageFromSelfDestruct = Data.EffectSpec.GetDynamicAssetTags().HasTagExact(TAG_Gameplay_DamageSelfDestruct);

			if (Data.Target.HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity) && !bIsDamageFromSelfDestruct)
			{
				// Do not take away any health.
				Data.EvaluatedData.Magnitude = 0.0f;
				return false;
			}
		}
	}

	// Save the current health
	HealthBeforeAttributeChange = GetHealth();
	MaxHealthBeforeAttributeChange = GetMaxHealth();

	return true;
}

void UArenaHealthSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	const FGameplayEffectContextHandle& EffectContext = Data.EffectSpec.GetEffectContext();
	AActor* Instigator = EffectContext.GetOriginalInstigator();
	AActor* Causer = EffectContext.GetEffectCauser();

	if (Data.EvaluatedData.Attribute == GetDamageAttribute())
	{
		// Send a standardized verb message that other systems can observe
		if (Data.EvaluatedData.Magnitude > 0.0f)
		{
			FArenaVerbMessage Message;
			Message.Verb = TAG_Arena_Damage_Message;
			Message.Instigator = Data.EffectSpec.GetEffectContext().GetEffectCauser();
			Message.InstigatorTags = *Data.EffectSpec.CapturedSourceTags.GetAggregatedTags();
			Message.Target = GetOwningActor();
			Message.TargetTags = *Data.EffectSpec.CapturedTargetTags.GetAggregatedTags();
			
			Message.Magnitude = Data.EvaluatedData.Magnitude;

			UGameplayMessageSubsystem& MessageSystem = UGameplayMessageSubsystem::Get(GetWorld());
			MessageSystem.BroadcastMessage(Message.Verb, Message);
		}
		
		// Convert into -Health and then clamp
		SetHealth(FMath::Clamp(GetHealth() - GetDamage(), 0, GetMaxHealth()));
		SetDamage(0.0f);

		// Confirm actual health loss before sending feedback to the attacker.
		if (GetOwningActor()->HasAuthority() && GetHealth() < HealthBeforeAttributeChange)
		{
			// Only the current damage application can identify a direct impact.
			const bool bDirectHit = Data.EffectSpec.GetDynamicAssetTags().HasTagExact(ArenaGameplayTags::DamageType_Grenade_DirectHit);
			if (bDirectHit)
			{
				ArenaHealth::RecordDirectHit(GetWorld(), Instigator, GetOwningActor());
			}

			UAbilitySystemComponent* SourceASC = EffectContext.GetOriginalInstigatorAbilitySystemComponent();
			const UArenaTeamSubsystem* Teams = GetWorld()->GetSubsystem<UArenaTeamSubsystem>();
			if (SourceASC && SourceASC->AbilityActorInfo.IsValid() && Teams &&
				Teams->CompareTeams(SourceASC->GetAvatarActor(), Data.Target.GetAvatarActor()) == EArenaTeamComparison::DifferentTeams)
			{
				if (AArenaPlayerController* Attacker = Cast<AArenaPlayerController>(SourceASC->AbilityActorInfo->PlayerController.Get()))
				{
					const bool bKilled = GetHealth() <= 0.0f;
					const EArenaHitFeedbackType FeedbackType = bKilled
						? (bDirectHit ? EArenaHitFeedbackType::InstantKill : EArenaHitFeedbackType::Kill)
						: EArenaHitFeedbackType::Hit;
					Attacker->NotifyEnemyHit(FeedbackType, Data.Target.GetAvatarActor(), HealthBeforeAttributeChange - GetHealth());
				}
			}
		}
	}

	else if (Data.EvaluatedData.Attribute == GetHealingAttribute())
	{
		// Convert into +Health and then clamp
		SetHealth(FMath::Clamp(GetHealth() + GetHealing(), 0, GetMaxHealth()));
		SetHealing(0.0f);
	}

	else if (Data.EvaluatedData.Attribute == GetMaxHealthAttribute())
	{
		// Clamp health to new max
		SetHealth(FMath::Clamp(GetHealth(), 0, GetMaxHealth()));
		OnMaxHealthChanged.Broadcast(Instigator, Causer, nullptr, GetMaxHealth() - MaxHealthBeforeAttributeChange, MaxHealthBeforeAttributeChange, GetMaxHealth());
	}

	if (GetHealth() != HealthBeforeAttributeChange)
	{
		OnHealthChanged.Broadcast(Instigator, Causer, &Data.EffectSpec, Data.EvaluatedData.Magnitude, HealthBeforeAttributeChange, GetHealth());
	}

	if ((GetHealth() <= 0.0f) && !bOutOfHealth)
	{
		OnOutOfHealth.Broadcast(Instigator, Causer, &Data.EffectSpec, Data.EvaluatedData.Magnitude, HealthBeforeAttributeChange, GetHealth());
	}

	bOutOfHealth = (GetHealth() <= 0.0f);
}

void UArenaHealthSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);

	ClampAttribute(Attribute, NewValue);
}

void UArenaHealthSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);
	
	ClampAttribute(Attribute, NewValue);
}

void UArenaHealthSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	if (Attribute == GetMaxHealthAttribute())
	{
		UArenaAbilitySystemComponent* ArenaASC = GetArenaAbilitySystemComponent();
		check(ArenaASC);
		
		// If the new max health is less than the old max health and current health is greater than new max health, clamp the current health to match.
		if (GetHealth() > NewValue)
		{
			float OldHealth = GetHealth();
			ArenaASC->ApplyModToAttribute(GetHealthAttribute(), EGameplayModOp::Override, NewValue);
			
			OnHealthChanged.Broadcast(nullptr, nullptr, nullptr, 0.0f, OldHealth, GetHealth());
			OnMaxHealthChanged.Broadcast(nullptr, nullptr, nullptr, 0.0f, GetMaxHealth(), NewValue);
		}
	}
	
	if (bOutOfHealth && (GetHealth() > 0.0f))
	{
		bOutOfHealth = false;
	}
}

void UArenaHealthSet::ClampAttribute(const FGameplayAttribute& Attribute, float& NewValue) const
{
	if (Attribute == GetHealthAttribute())
	{
		NewValue = FMath::Floor(NewValue);
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxHealth());
	}

	else if (Attribute == GetMaxHealthAttribute())
	{
		NewValue = FMath::Floor(NewValue);
		NewValue = FMath::Max(NewValue, 1.0f);
	}
}

