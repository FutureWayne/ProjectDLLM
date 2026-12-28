// Copyright Ludens Studio. All Rights Reserved.

#include "Actor/ArenaEffectActor.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

AArenaEffectActor::AArenaEffectActor()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AArenaEffectActor::InitializeEffect_Implementation(const UArenaEffectActorDefinition* Definition)
{
}

void AArenaEffectActor::SetSource(APawn* InInstigator, UAbilitySystemComponent* InSourceAbilitySystem)
{
	SourceAbilitySystem = InSourceAbilitySystem
		? InSourceAbilitySystem
		: UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InInstigator);

	if (!SourceActor.IsValid() && SourceAbilitySystem.IsValid())
	{
		// For players this is the PlayerState, which outlives the Pawn and keeps team and attribution resolvable.
		SourceActor = SourceAbilitySystem->GetOwnerActor();
	}

	// The instigator link survives death but is cleared once the Pawn is collected.
	SetInstigator(InInstigator);
}

AActor* AArenaEffectActor::GetSourceActor() const
{
	return SourceActor.IsValid() ? SourceActor.Get() : GetInstigator();
}

void AArenaEffectActor::SetSourceGrenadeDefinition(const UArenaGrenadeDefinitionData* InSourceGrenadeDefinition)
{
	SourceGrenadeDefinition = InSourceGrenadeDefinition;
}

// Called when the game starts or when spawned
void AArenaEffectActor::BeginPlay()
{
	Super::BeginPlay();

	// Spawners that predate SetSource still need a captured source before their instigator disappears.
	if (!SourceAbilitySystem.IsValid() && !SourceActor.IsValid() && GetInstigator())
	{
		SetSource(GetInstigator(), nullptr);
	}
}

void AArenaEffectActor::ApplyEffectToTarget(AActor* Target, TSubclassOf<UGameplayEffect> GameplayEffectClass)
{
	UAbilitySystemComponent* InstigatorASC = GetSourceAbilitySystem();
	if (!InstigatorASC)
	{
		InstigatorASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetSourceActor());
	}

	UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
	if (TargetASC == nullptr)
	{
		return;
	}

	// Some effect actors may not have an instigator, such as the respawn chamber
	if (InstigatorASC == nullptr)
	{
		InstigatorASC = TargetASC;
	}

	check(GameplayEffectClass);
	FGameplayEffectContextHandle EffectContext = InstigatorASC->MakeEffectContext();
	EffectContext.AddSourceObject(this);
	const FGameplayEffectSpecHandle SpecHandle = InstigatorASC->MakeOutgoingSpec(GameplayEffectClass, 1, EffectContext);
	const FActiveGameplayEffectHandle ActiveEffectHandle = InstigatorASC->ApplyGameplayEffectSpecToTarget(*SpecHandle.Data.Get(), TargetASC);

	const bool bIsInfinite = SpecHandle.Data.Get()->Def.Get()->DurationPolicy == EGameplayEffectDurationType::Infinite;
	// Simulated overlaps (including the respawn room) can return an invalid non-authoritative handle.
	if (bIsInfinite && ActiveEffectHandle.IsValid() && InfiniteEffectRemovalPolicy == EEffectRemovalPolicy::RemoveOnEndOverlap)
	{
		OverlapEffects.FindOrAdd(Target).AddUnique(ActiveEffectHandle);
		Target->OnEndPlay.AddUniqueDynamic(this, &ThisClass::HandleTargetEndPlay);
		if (APawn* Pawn = Cast<APawn>(Target))
		{
			Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &ThisClass::HandleControllerChanged);
		}
	}

	if (!bIsInfinite)
	{
		Destroy();
	}
}

void AArenaEffectActor::OnOverlap(AActor* TargetActor)
{
	if (InstantEffectApplicationPolicy == EEffectApplicationPolicy::ApplyOnOverlap)
	{
		ApplyEffectToTarget(TargetActor, InstantGameplayEffectClass);
	}

	if (DurationEffectApplicationPolicy == EEffectApplicationPolicy::ApplyOnOverlap)
	{
		ApplyEffectToTarget(TargetActor, DurationGameplayEffectClass);
	}

	if (InfiniteEffectApplicationPolicy == EEffectApplicationPolicy::ApplyOnOverlap)
	{
		ApplyEffectToTarget(TargetActor, InfiniteGameplayEffectClass);
	}
}

void AArenaEffectActor::OnEndOverlap(AActor* TargetActor)
{
	if (InstantEffectApplicationPolicy == EEffectApplicationPolicy::ApplyOnEndOverlap)
	{
		ApplyEffectToTarget(TargetActor, InstantGameplayEffectClass);
	}

	if (DurationEffectApplicationPolicy == EEffectApplicationPolicy::ApplyOnEndOverlap)
	{
		ApplyEffectToTarget(TargetActor, DurationGameplayEffectClass);
	}

	if (InfiniteEffectApplicationPolicy == EEffectApplicationPolicy::ApplyOnEndOverlap)
	{
		ApplyEffectToTarget(TargetActor, InfiniteGameplayEffectClass);
	}

	ReleaseOverlapEffects(TargetActor);
}

void AArenaEffectActor::HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (OldController && OldController != NewController)
	{
		ReleaseOverlapEffects(Pawn);
	}
}

void AArenaEffectActor::HandleTargetEndPlay(AActor* Target, EEndPlayReason::Type Reason)
{
	ReleaseOverlapEffects(Target);
}

void AArenaEffectActor::ReleaseOverlapEffects(AActor* Target)
{
	TArray<FActiveGameplayEffectHandle> Handles;
	if (!Target || !OverlapEffects.RemoveAndCopyValue(Target, Handles))
	{
		return;
	}

	Target->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleTargetEndPlay);
	if (APawn* Pawn = Cast<APawn>(Target))
	{
		Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleControllerChanged);
	}
	for (const FActiveGameplayEffectHandle& Handle : Handles)
	{
		if (UAbilitySystemComponent* ASC = Handle.GetOwningAbilitySystemComponent())
		{
			ASC->RemoveActiveGameplayEffect(Handle, 1);
		}
	}
}

void AArenaEffectActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	TArray<TWeakObjectPtr<AActor>> Targets;
	OverlapEffects.GetKeys(Targets);
	for (const auto& Target : Targets)
	{
		ReleaseOverlapEffects(Target.Get());
	}
	Super::EndPlay(EndPlayReason);
}
