// Copyright Ludens Studio. All Rights Reserved.


#include "Character/ArenaHealthComponent.h"

#include "ArenaGameplayTags.h"
#include "ArenaLogChannels.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "Actor/ArenaEffectActor.h"
#include "Messages/ArenaEliminationMessage.h"
#include "Messages/ArenaVerbMessage.h"
#include "Messages/ArenaVerbMessageHelpers.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameplayEffect.h"
#include "GameFramework/PlayerState.h"
#include "Player/ArenaPlayerController.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaHealthComponent)

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Arena_Elimination_Message, "Arena.Elimination.Message");

namespace ArenaHealthComponent
{
	/** Grenades put their thrown definition in the context; effect actors they spawn carry it themselves. */
	const UArenaGrenadeDefinitionData* FindSourceGrenadeDefinition(const FGameplayEffectSpec& DamageEffectSpec)
	{
		const UObject* SourceObject = DamageEffectSpec.GetEffectContext().GetSourceObject();
		if (const UArenaGrenadeDefinitionData* GrenadeDefinition = Cast<UArenaGrenadeDefinitionData>(SourceObject))
		{
			return GrenadeDefinition;
		}

		if (const AArenaEffectActor* EffectActor = Cast<AArenaEffectActor>(SourceObject))
		{
			return EffectActor->GetSourceGrenadeDefinition();
		}

		return nullptr;
	}
}


// Sets default values for this component's properties
UArenaHealthComponent::UArenaHealthComponent(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bCanEverTick = false;

	SetIsReplicatedByDefault(true);

	AbilitySystemComponent = nullptr;
	HealthSet = nullptr;
	DeathState = EArenaDeathState::NotDead;
}

void UArenaHealthComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UArenaHealthComponent, DeathState);
}

bool UArenaHealthComponent::IsCurrentAvatar() const
{
	return IsValid(GetOwner()) && IsValid(AbilitySystemComponent) && AbilitySystemComponent->GetAvatarActor() == GetOwner();
}

void UArenaHealthComponent::InitializeWithAbilitySystem(UArenaAbilitySystemComponent* InASC)
{
	AActor* Owner = GetOwner();
	if (!IsValid(Owner) || !IsValid(InASC) || InASC->GetAvatarActor() != Owner)
	{
		UE_LOG(LogArenaAbilitySystem, Error, TEXT("Cannot bind health for %s without its current ASC avatar."), *GetNameSafe(Owner));
		return;
	}

	if (AbilitySystemComponent == InASC && HealthSet)
	{
		return;
	}

	UninitializeFromAbilitySystem();
	HealthSet = InASC->GetSet<UArenaHealthSet>();
	if (!HealthSet)
	{
		UE_LOG(LogArenaAbilitySystem, Error, TEXT("Cannot bind health for %s without a health set."), *GetNameSafe(Owner));
		return;
	}

	AbilitySystemComponent = InASC;
	HealthSet->OnHealthChanged.AddUObject(this, &UArenaHealthComponent::HandleHealthChanged);
	HealthSet->OnMaxHealthChanged.AddUObject(this, &UArenaHealthComponent::HandleMaxHealthChanged);
	HealthSet->OnOutOfHealth.AddUObject(this, &UArenaHealthComponent::HandleOutOfHealth);

	// A late observer may already have received the current health on the player state.
	if (Owner->HasAuthority())
	{
		AbilitySystemComponent->SetNumericAttributeBase(UArenaHealthSet::GetHealthAttribute(), HealthSet->GetMaxHealth());
	}

	ClearGameplayTags();
	
	OnHealthChanged.Broadcast(this, HealthSet->GetHealth(), HealthSet->GetHealth(), nullptr);
	OnMaxHealthChanged.Broadcast(this, HealthSet->GetMaxHealth(), HealthSet->GetMaxHealth(), nullptr);
}

void UArenaHealthComponent::UninitializeFromAbilitySystem()
{
	ClearGameplayTags();
	
	if (HealthSet)
	{
		HealthSet->OnHealthChanged.RemoveAll(this);
		HealthSet->OnMaxHealthChanged.RemoveAll(this);
		HealthSet->OnOutOfHealth.RemoveAll(this);
	}

	AbilitySystemComponent = nullptr;
	HealthSet = nullptr;
}

float UArenaHealthComponent::GetHealth() const
{
	return HealthSet && IsCurrentAvatar() ? HealthSet->GetHealth() : 0.0f;
}

float UArenaHealthComponent::GetMaxHealth() const
{
	return HealthSet && IsCurrentAvatar() ? HealthSet->GetMaxHealth() : 0.0f;
}

float UArenaHealthComponent::GetHealthNormalized() const
{
	const float MaxHealth = GetMaxHealth();
	return MaxHealth > 0.0f ? GetHealth() / MaxHealth : 0.0f;
}

FArenaVerbMessage UArenaHealthComponent::MakeEliminationMessage(AActor* DamageInstigator, const FGameplayEffectSpec& Damage) const
{
	FArenaVerbMessage Message;
	Message.Verb = TAG_Arena_Elimination_Message;
	Message.Instigator = DamageInstigator;
	Message.InstigatorTags = *Damage.CapturedSourceTags.GetAggregatedTags();
	Message.Target = UArenaVerbMessageHelpers::GetPlayerStateFromObject(GetOwner());
	Message.TargetTags = *Damage.CapturedTargetTags.GetAggregatedTags();
	Message.ContextObject = ArenaHealthComponent::FindSourceGrenadeDefinition(Damage);

	if (DamageInstigator == Message.Target)
	{
		Message.ContextTags.AddTag(TAG_Gameplay_DamageSelfDestruct);
	}
	else if (const UArenaTeamSubsystem* Teams = GetWorld()->GetSubsystem<UArenaTeamSubsystem>())
	{
		const EArenaTeamComparison Comparison = Teams->CompareTeams(DamageInstigator, Message.Target);
		if (Comparison == EArenaTeamComparison::OnSameTeam)
		{
			Message.ContextTags.AddTag(TAG_Gameplay_DamageFromAlly);
		}
		else if (Comparison == EArenaTeamComparison::DifferentTeams || Comparison == EArenaTeamComparison::InvalidArgument)
		{
			Message.ContextTags.AddTag(TAG_Gameplay_DamageFromEnemy);
		}
	}

	return Message;
}

void UArenaHealthComponent::StartDeath()
{
	if (DeathState != EArenaDeathState::NotDead)
	{
		return;
	}

	DeathState = EArenaDeathState::DeathStarted;

	// Apply dying tag
	if (IsCurrentAvatar())
	{
		AbilitySystemComponent->SetLooseGameplayTagCount(ArenaGameplayTags::Status_Death_Dying, 1);
	}

	AActor* Owner = GetOwner();
	check(Owner);

	OnDeathStarted.Broadcast(Owner);

	Owner->ForceNetUpdate();
}

void UArenaHealthComponent::FinishDeath()
{
	if (DeathState != EArenaDeathState::DeathStarted)
	{
		return;
	}

	DeathState = EArenaDeathState::DeathFinished;

	// Clear dying tag
	if (IsCurrentAvatar())
	{
		AbilitySystemComponent->SetLooseGameplayTagCount(ArenaGameplayTags::Status_Death_Dead, 1);
	}

	AActor* Owner = GetOwner();
	check(Owner);

	OnDeathFinished.Broadcast(Owner);

	Owner->ForceNetUpdate();
}

void UArenaHealthComponent::DamageSelfDestruct(bool bFellOutOfWorld)
{
	if (!GetOwner()->HasAuthority() || IsDeadOrDying() || !IsCurrentAvatar() ||
		!SelfDestructEffect || GetHealth() <= 0.0f)
	{
		return;
	}

	// Fall deaths go through the same damage, death and respawn delegates as combat.
	const UGameplayEffect* Effect = GetDefault<UGameplayEffect>(SelfDestructEffect);
	FGameplayEffectSpec Spec(Effect, AbilitySystemComponent->MakeEffectContext(), 1.0f);
	Spec.AddDynamicAssetTag(TAG_Gameplay_DamageSelfDestruct);
	if (bFellOutOfWorld)
	{
		Spec.AddDynamicAssetTag(TAG_Gameplay_FellOutOfWorld);
	}
	AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(Spec);
}

void UArenaHealthComponent::OnUnregister()
{
	UninitializeFromAbilitySystem();
	
	Super::OnUnregister();
}

void UArenaHealthComponent::ClearGameplayTags()
{
	// On clients an old pawn may unregister after the same ASC has switched to its replacement.
	if (IsCurrentAvatar())
	{
		AbilitySystemComponent->SetLooseGameplayTagCount(ArenaGameplayTags::Status_Death_Dying, 0);
		AbilitySystemComponent->SetLooseGameplayTagCount(ArenaGameplayTags::Status_Death_Dead, 0);
	}
}

void UArenaHealthComponent::HandleHealthChanged(AActor* DamageInstigator, AActor* DamageCauser,
                                                const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	if (IsCurrentAvatar())
	{
		OnHealthChanged.Broadcast(this, OldValue, NewValue, DamageInstigator);
	}
}

void UArenaHealthComponent::HandleMaxHealthChanged(AActor* DamageInstigator, AActor* DamageCauser,
	const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	if (IsCurrentAvatar())
	{
		OnMaxHealthChanged.Broadcast(this, OldValue, NewValue, DamageInstigator);
	}
}

void UArenaHealthComponent::HandleOutOfHealth(AActor* DamageInstigator, AActor* DamageCauser,
	const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	if (!DamageEffectSpec || !IsCurrentAvatar() || bHandledFatalDamage || !GetOwner()->HasAuthority())
	{
		return;
	}

	// A synchronous listener can re-enter the health set before its own out-of-health flag is updated.
	bHandledFatalDamage = true;
	UGameplayMessageSubsystem& Messages = UGameplayMessageSubsystem::Get(this);
	const FArenaVerbMessage Elimination = MakeEliminationMessage(DamageInstigator, *DamageEffectSpec);
	APawn* Victim = Cast<APawn>(GetOwner());
	if (Victim)
	{
		FArenaEliminationMessage::Publish(Victim, DamageInstigator, *DamageEffectSpec);
		if (AArenaPlayerController* VictimController = Cast<AArenaPlayerController>(Victim->GetController()))
		{
			APawn* Killer = Cast<APawn>(DamageInstigator);
			if (const AController* InstigatorController = Cast<AController>(DamageInstigator))
			{
				Killer = InstigatorController->GetPawn();
			}
			else if (const APlayerState* InstigatorState = Cast<APlayerState>(DamageInstigator))
			{
				Killer = InstigatorState->GetPawn();
			}
			VictimController->BeginKillCamera(Victim, Killer == Victim ? nullptr : Killer);
		}
	}

	// A settlement listener may have released the pawn. Never send its death to the next avatar.
	if (IsCurrentAvatar())
	{
		FGameplayEventData Payload;
		Payload.EventTag = ArenaGameplayTags::GameplayEvent_Death;
		Payload.Instigator = DamageInstigator;
		Payload.Target = GetOwner();
		Payload.OptionalObject = DamageEffectSpec->Def;
		Payload.ContextHandle = DamageEffectSpec->GetEffectContext();
		Payload.InstigatorTags = Elimination.InstigatorTags;
		Payload.TargetTags = Elimination.TargetTags;
		Payload.EventMagnitude = DamageMagnitude;

		FScopedPredictionWindow NewScopedWindow(AbilitySystemComponent, true);
		AbilitySystemComponent->HandleGameplayEvent(Payload.EventTag, &Payload);
	}

	// Preserve the scoring/feed delivery order even when the death ability detached the pawn.
	Messages.BroadcastMessage(Elimination.Verb, Elimination);
}

void UArenaHealthComponent::OnRep_DeathState(EArenaDeathState OldDeathState)
{
	const EArenaDeathState NewDeathState = DeathState;

	DeathState = OldDeathState;

	if (OldDeathState > NewDeathState)
	{
		// The server is trying to set us back but we've already predicted past the server state.
		UE_LOG(LogTemp, Warning, TEXT("ArenaHealthComponent: Predicted past server death state [%d] -> [%d] for owner [%s]."), (uint8)OldDeathState, (uint8)NewDeathState, *GetNameSafe(GetOwner()));
		return;
	}

	if (OldDeathState == EArenaDeathState::NotDead)
	{
		if (NewDeathState == EArenaDeathState::DeathStarted)
		{
			StartDeath();
		}
		else if (NewDeathState == EArenaDeathState::DeathFinished)
		{
			StartDeath();
			FinishDeath();
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("ArenaHealthComponent: Invalid death transition [%d] -> [%d] for owner [%s]."), (uint8)OldDeathState, (uint8)NewDeathState, *GetNameSafe(GetOwner()));
		}
	}

	else if (OldDeathState == EArenaDeathState::DeathStarted)
	{
		if (NewDeathState == EArenaDeathState::DeathFinished)
		{
			FinishDeath();
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("ArenaHealthComponent: Invalid death transition [%d] -> [%d] for owner [%s]."), (uint8)OldDeathState, (uint8)NewDeathState, *GetNameSafe(GetOwner()));
		}
	}

	ensureMsgf((DeathState == NewDeathState), TEXT("ArenaHealthComponent: Death transition failed [%d] -> [%d] for owner [%s]."), (uint8)OldDeathState, (uint8)NewDeathState, *GetNameSafe(GetOwner()));
}

