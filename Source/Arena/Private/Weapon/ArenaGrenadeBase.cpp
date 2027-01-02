// Copyright Ludens Studio. All Rights Reserved.

#include "Weapon/ArenaGrenadeBase.h"

#include "AbilitySystemComponent.h"
#include "ArenaGameplayTags.h"
#include "AbilitySystemGlobals.h"
#include "Character/ArenaHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GameplayCueFunctionLibrary.h"
#include "GameplayCueManager.h"
#include "GameplayCueSet.h"
#include "GameplayEffect.h"
#include "Interfaces/ArenaGrenadePortal.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Misc/App.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Actor/ArenaEffectActor.h"
#include "Components/BoxComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Net/UnrealNetwork.h"
#include "System/ArenaSystemStatics.h"
#include "Teams/ArenaTeamAgentInterface.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "UI/ArenaUIColorLibrary.h"
#include "Weapon/ArenaGrenadeCosmetic.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Weapon/ArenaGrenadeMovementComponent.h"

// Sets default values
AArenaGrenadeBase::AArenaGrenadeBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	CollisionComponent = CreateDefaultSubobject<UBoxComponent>(TEXT("BoxComponent"));
	CollisionComponent->SetCollisionProfileName("BlockAllDynamic");
	CollisionComponent->SetCollisionObjectType(ECC_GameTraceChannel1);
	CollisionComponent->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
	CollisionComponent->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore);
	SetRootComponent(CollisionComponent);

	ProjectileMovementComponent = CreateDefaultSubobject<UArenaGrenadeMovementComponent>(TEXT("ProjectileMovementComponent"));
	ProjectileMovementComponent->bAutoActivate = true;
	ProjectileMovementComponent->bInterpMovement = true;
	ProjectileMovementComponent->bInterpRotation = true;

	SetReplicates(true);
	SetReplicatingMovement(true);
	SetNetUpdateFrequency(100.0f);
}

void AArenaGrenadeBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AArenaGrenadeBase, GrenadeDefinitionData);
	DOREPLIFETIME_CONDITION(AArenaGrenadeBase, ThrowerTeamId, COND_InitialOnly);
}

void AArenaGrenadeBase::SetGrenadeParameter_Implementation(const UArenaGrenadeDefinitionData* InGrenadeDefinitionData)
{
	if (InGrenadeDefinitionData)
	{
		GrenadeDefinitionData = InGrenadeDefinitionData;
		ProjectileMovementComponent->InitialSpeed = GrenadeDefinitionData->ProjectileSpeed;
		ProjectileMovementComponent->MaxSpeed = GrenadeDefinitionData->ProjectileSpeed;
		ProjectileMovementComponent->bShouldBounce = GrenadeDefinitionData->bShouldBounce;
		ProjectileMovementComponent->ProjectileGravityScale = GrenadeDefinitionData->GravityScale;
		ProjectileMovementComponent->Bounciness = GrenadeDefinitionData->Bounciness;
		ProjectileMovementComponent->Friction = GrenadeDefinitionData->Friction;
		ProjectileMovementComponent->MinFrictionFraction = GrenadeDefinitionData->MinFrictionFraction;
		ProjectileMovementComponent->Velocity = GetActorForwardVector() * GrenadeDefinitionData->ProjectileSpeed;

		SpawnCosmeticActor();
		PrepareExplosionCue();
		SetupVFX();
		StartFlight();
	}
}

void AArenaGrenadeBase::SetGrenadeExplosionTimer_Implementation(float TimeBeforeExplosion)
{
	GetWorldTimerManager().ClearTimer(ExplosionCountdownTimerHandle);
	if (bDetonationFired)
	{
		return;
	}

	if (TimeBeforeExplosion > 0.0f)
	{
		GetWorldTimerManager().SetTimer(ExplosionCountdownTimerHandle, this, &AArenaGrenadeBase::Detonate, TimeBeforeExplosion, false);
	}
	else
	{
		// The throwing ability subtracts cooking and montage time. An expired fuse must not disarm the grenade.
		Detonate();
	}
}

void AArenaGrenadeBase::SetSourceAbilitySystem(UAbilitySystemComponent* InSourceAbilitySystem)
{
	if (InSourceAbilitySystem)
	{
		SourceAbilitySystem = InSourceAbilitySystem;
	}
}

UAbilitySystemComponent* AArenaGrenadeBase::GetSourceAbilitySystem() const
{
	if (SourceAbilitySystem.IsValid())
	{
		return SourceAbilitySystem.Get();
	}

	// A submunition spawned from another grenade inherits the original thrower.
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetInstigator());
}

void AArenaGrenadeBase::SetSourceGrenadeDefinition(const UArenaGrenadeDefinitionData* InSourceGrenadeDefinition)
{
	if (InSourceGrenadeDefinition)
	{
		SourceGrenadeDefinition = InSourceGrenadeDefinition;
	}
}

const UArenaGrenadeDefinitionData* AArenaGrenadeBase::GetSourceGrenadeDefinition() const
{
	return SourceGrenadeDefinition ? SourceGrenadeDefinition.Get() : GrenadeDefinitionData.Get();
}

int32 AArenaGrenadeBase::GetThrowerTeamId() const
{
	return GenericTeamIdToInteger(ThrowerTeamId);
}

FHitResult AArenaGrenadeBase::GetDetonationSurfaceHit() const
{
	return bDetonationFired ? LastSurfaceHit : FHitResult();
}

void AArenaGrenadeBase::BeginPlay()
{
	Super::BeginPlay();

	// The launch multicast can open the actor channel before its server implementation runs.
	if (HasAuthority())
	{
		if (const UArenaTeamSubsystem* Teams = GetWorld()->GetSubsystem<UArenaTeamSubsystem>())
		{
			// Payloads and submunitions may launch after the original pawn has been released.
			const int32 TeamId = Teams->FindTeamFromObject(GetInstigator());
			ThrowerTeamId = IntegerToGenericTeamId(TeamId != INDEX_NONE ? TeamId : Teams->FindTeamFromObject(GetOwner()));
		}
	}
	else if (GrenadeDefinitionData)
	{
		// A client becoming relevant after launch did not receive the original multicast.
		SetupVFX();
	}

	// The fuse can outlive the thrower, so capture the source while the Pawn is still alive.
	SourceAbilitySystem = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetInstigator());

	if (ACharacter* Character = Cast<ACharacter>(GetInstigator()))
	{
		Character->GetCapsuleComponent()->IgnoreActorWhenMoving(this, true);
		CollisionComponent->IgnoreActorWhenMoving(Character, true);
	}
}

void AArenaGrenadeBase::Detonate()
{
	if (!HasAuthority())
	{
		return;
	}

	const FVector Origin = GetActorLocation();
	const bool bNearSurfaceHit = LastSurfaceHit.IsValidBlockingHit() &&
		FVector::DistSquared(Origin, LastSurfaceHit.Location) <= CollisionComponent->GetScaledBoxExtent().SizeSquared();
	MulticastDetonateAt(Origin, bNearSurfaceHit ? LastSurfaceHit.ImpactPoint : FVector::ZeroVector,
		bNearSurfaceHit ? LastSurfaceHit.ImpactNormal : FVector::ZeroVector);
}

void AArenaGrenadeBase::MulticastDetonateAt_Implementation(FVector_NetQuantize10 Origin,
	FVector_NetQuantize10 SurfacePoint, FVector_NetQuantizeNormal SurfaceNormal)
{
	if (bDetonationFired || GrenadeDefinitionData == nullptr)
	{
		return;
	}

	bDetonationFired = true;
	LastSurfaceHit.Reset();
	LastSurfaceHit.bBlockingHit = !SurfaceNormal.IsNearlyZero();
	LastSurfaceHit.ImpactPoint = SurfacePoint;
	LastSurfaceHit.ImpactNormal = SurfaceNormal;
	GetWorldTimerManager().ClearTimer(ExplosionCountdownTimerHandle);

	if (GrenadeDefinitionData->ExplosionCueTag.IsValid() && GetNetMode() != NM_DedicatedServer && FApp::CanEverRender())
	{
		FGameplayCueParameters GameplayCueParameters;
		GameplayCueParameters.Location = Origin;
		// The grenade is destroyed below; its burst cannot wait for a missing cue class to load asynchronously.
		PrepareExplosionCue();
		UGameplayCueFunctionLibrary::ExecuteGameplayCueOnActor(this, GrenadeDefinitionData->ExplosionCueTag, GameplayCueParameters);
	}

	// Hide Mesh
	if (SpawnedCosmeticActor.Get())
	{
		SpawnedCosmeticActor->SetActorHiddenInGame(true);
	}

	// Deactivate Projectile Movement
	ProjectileMovementComponent->Deactivate();

	// On Server, capture all pawns and destructible objects within the explosion radius
	if (HasAuthority())
	{
		TArray<AActor*> OverlappingActors;
		if (GrenadeDefinitionData->ExplosionGameplayEffect && GetActorsWithinExplosionRadius(OverlappingActors))
		{
			for (AActor* OverlappingActor : OverlappingActors)
			{
				TArray<AActor*> IgnoreActors = OverlappingActors;

				if (DirectHitTarget.IsValid())
				{
					IgnoreActors.Add(DirectHitTarget.Get());
				}

				if (!IsValid(OverlappingActor))
				{
					continue;
				}

				IgnoreActors.Remove(OverlappingActor);

				// Trace to check for valid line of sight while ignoring other pawns in radius, so they don't block the hit
				FHitResult HitResult;
				EDrawDebugTrace::Type DrawDebugType = bDrawDebug ? EDrawDebugTrace::ForDuration : EDrawDebugTrace::None;
				bool bHit = UKismetSystemLibrary::LineTraceSingle(GetWorld(), GetActorLocation(), OverlappingActor->GetActorLocation(), UEngineTypes::ConvertToTraceType(ECC_GameTraceChannel1), true, IgnoreActors, DrawDebugType, HitResult, true, FLinearColor::Red, FLinearColor::Green, 5.0f);

				if (bHit && HitResult.GetActor() == OverlappingActor)
				{
					if (bDrawDebug)
					{
						DrawDebugSphere(GetWorld(), HitResult.ImpactPoint, 10.0f, 12, FColor::Green, false, 5.0f);
					}
					ApplyDamageToTarget(OverlappingActor, HitResult, false);
				}
			}
		}

		if (IsValid(SpawnedCosmeticActor))
		{
			SpawnedCosmeticActor->Destroy();
		}

		SpawnActorsOnDetonation();
		PostDetonation();
		Destroy();
	}
}

void AArenaGrenadeBase::PostDetonation_Implementation()
{
}

bool AArenaGrenadeBase::ShouldDetonateOnImpact_Implementation(FHitResult HitResult) const
{
	bool bShouldDetonate = false;

	if (GrenadeDefinitionData == nullptr)
	{
		return bShouldDetonate;
	}

	if (GrenadeDefinitionData->ImpactDetonationPolicy.HasTagExact(TAG_DetonationPolicy_OnImpact))
	{
		bShouldDetonate = true;
	}

	if (GrenadeDefinitionData->ImpactDetonationPolicy.HasTagExact(TAG_DetonationPolicy_OnHitValidTarget))
	{
		if (UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(HitResult.GetActor()))
		{
			bShouldDetonate |= IsValid(TargetASC);
		}
	}

	if (GrenadeDefinitionData->ImpactDetonationPolicy.HasTagExact(TAG_DetonationPolicy_OnHitHorizontal))
	{
		bShouldDetonate |= HitResult.ImpactNormal.Z > 0.7f;
	}

	return bShouldDetonate;
}

void AArenaGrenadeBase::SpawnEffectActor_Implementation(const FTransform& SpawnTransform,
	const TSubclassOf<AArenaEffectActor> EffectActorClass, const UArenaEffectActorDefinition* EffectDefinition,
	int32 SpawnCount, float SpawnRadius)
{
	if (EffectActorClass == nullptr || SpawnCount <= 0 || !HasAuthority())
	{
		return;
	}

	// Golden angle in radians: PI * (3 - sqrt(5))
	constexpr float GoldenAngleRad = 2.39996323f;
	const int32 Count = FMath::Min(SpawnCount, 64);
	const float MaxRadius = FMath::Max(0.f, SpawnRadius);

	for (int32 Index = 0; Index < Count; ++Index)
	{
		// Sunflower disk sampling is deterministic; the first patch remains at the spawn origin.
		const float Radius = Count > 1 ? MaxRadius * FMath::Sqrt(static_cast<float>(Index) / (Count - 1)) : 0.f;
		const float Angle = Index * GoldenAngleRad;
		FTransform NewSpawnTransform = SpawnTransform;
		NewSpawnTransform.AddToTranslation(FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.f));

		AArenaEffectActor* SpawnedEffectActor = GetWorld()->SpawnActorDeferred<AArenaEffectActor>(
			EffectActorClass, NewSpawnTransform, GetOwner(), GetInstigator(), ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!SpawnedEffectActor)
		{
			continue;
		}

		// Ignore collision between the spawned effect actor and the grenade
		CollisionComponent->IgnoreActorWhenMoving(SpawnedEffectActor, true);
		// Hand over the source that was captured at launch; the thrower's Pawn may already be gone.
		SpawnedEffectActor->SetSource(GetInstigator(), GetSourceAbilitySystem());
		SpawnedEffectActor->SetSourceGrenadeDefinition(GetSourceGrenadeDefinition());
		SpawnedEffectActor->InitializeEffect(EffectDefinition);
		SpawnedEffectActor->FinishSpawning(NewSpawnTransform, true);
	}
}

void AArenaGrenadeBase::SpawnSecondaryGrenade_Implementation(const FTransform& SpawnTransform,
	const UArenaGrenadeDefinitionData* GrenadeDefinition, int32 SpawnCount)
{
	if (GrenadeDefinition == nullptr || SpawnCount <= 0 || !HasAuthority())
	{
		return;
	}

	// Evenly distribute the spawn count around the spawn transform
	const float AngleIncrement = 360.0f / SpawnCount;
	for (int32 Index = 0; Index < SpawnCount; Index++)
	{
		const FRotator Rotation = FRotator(30.0f, Index * AngleIncrement, 0.0f);
		FVector ForwardVector = UKismetMathLibrary::GetForwardVector(Rotation);
		FVector SpawnLocation = SpawnTransform.GetLocation() + (ForwardVector * 50.0f);
		FTransform NewSpawnTransform = FTransform(Rotation, SpawnLocation);
		if (AArenaGrenadeBase* Spawned = UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(
			this, NewSpawnTransform, GrenadeDefinition, GetOwner(), GetInstigator()))
		{
			// Inherit the original thrower so a submunition chain keeps attribution after the Pawn dies.
			Spawned->SetSourceAbilitySystem(GetSourceAbilitySystem());
			Spawned->SetSourceGrenadeDefinition(GetSourceGrenadeDefinition());
		}
	}
}

void AArenaGrenadeBase::StartFlight()
{
	if (GrenadeDefinitionData->TimeBeforeExplosion > 0.0f)
	{
		GetWorldTimerManager().SetTimer(ExplosionCountdownTimerHandle, this, &AArenaGrenadeBase::Detonate, GrenadeDefinitionData->TimeBeforeExplosion, false);
	}

	FTimerHandle PostLaunchCleanupTimerHandle;
	GetWorldTimerManager().SetTimer(PostLaunchCleanupTimerHandle, this, &AArenaGrenadeBase::PostLaunchCleanup, 0.15f, false);
}

void AArenaGrenadeBase::PrepareExplosionCue()
{
	if (!GrenadeDefinitionData || !GrenadeDefinitionData->ExplosionCueTag.IsValid() ||
		GetNetMode() == NM_DedicatedServer || !FApp::CanEverRender())
	{
		return;
	}

	UGameplayCueManager* CueManager = UAbilitySystemGlobals::Get().GetGameplayCueManager();
	UGameplayCueSet* CueSet = CueManager ? CueManager->GetRuntimeCueSet() : nullptr;
	const int32* CueIndex = CueSet ? CueSet->GameplayCueDataMap.Find(GrenadeDefinitionData->ExplosionCueTag) : nullptr;
	if (!CueIndex)
	{
		return;
	}

	int32 Index = *CueIndex;
	while (CueSet->GameplayCueData.IsValidIndex(Index))
	{
		FGameplayCueNotifyData& CueData = CueSet->GameplayCueData[Index];
		if (!CueData.LoadedGameplayCueClass)
		{
			CueData.LoadedGameplayCueClass = Cast<UClass>(CueData.GameplayCueNotifyObj.TryLoad());
		}

		Index = CueData.ParentDataIdx;
	}
}

void AArenaGrenadeBase::SetupVFX()
{
	if (!GrenadeDefinitionData || bDetonationFired || TrailComponent)
	{
		return;
	}

	TeamColor = UArenaTeamSubsystem::FindTeamColorFromId(GetThrowerTeamId());

	UNiagaraSystem* Trail = GrenadeDefinitionData->TrailEffect;
	if (!Trail || GetNetMode() == NM_DedicatedServer || !FApp::CanEverRender())
	{
		return;
	}

	TrailComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(Trail, CollisionComponent, NAME_None,
		FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, false, false);
	if (!TrailComponent)
	{
		return;
	}

	// Set the launch color before the first spawn. Existing systems use Team_Color as a red/blue selector.
	const FNiagaraVariable FactionParameter(FNiagaraTypeDefinition::GetColorDef(), TEXT("User.FactionColor"));
	if (Trail->GetExposedParameters().IndexOf(FactionParameter) != INDEX_NONE)
	{
		TrailComponent->SetVariableLinearColor(FactionParameter.GetName(),
			UArenaUIColorLibrary::GetTeamColor(GetThrowerTeamId(), EArenaFactionColorRole::Primary));
	}
	else
	{
		TrailComponent->SetVariableLinearColor(TEXT("Team_Color"), TeamColor);
	}
	TrailComponent->Activate();
}

void AArenaGrenadeBase::PostLaunchCleanup()
{
	// Reenable pawn / grenade collision, allow velocity to drive rotation
	if (ACharacter* Character = Cast<ACharacter>(GetInstigator()))
	{
		Character->GetCapsuleComponent()->IgnoreActorWhenMoving(this, false);
		CollisionComponent->IgnoreActorWhenMoving(Character, false);
	}
}

bool AArenaGrenadeBase::GetActorsWithinExplosionRadius(TArray<AActor*>& OutOverlappingActors) const
{
	if (bDrawDebug)
	{
		DrawDebugSphere(GetWorld(), GetActorLocation(), GrenadeDefinitionData->DetonationRadius, 12, FColor::Red, false, 5.0f);
	}

	// Capture all pawns in detonation radius
	TArray<TEnumAsByte<EObjectTypeQuery>> ObjectTypes;
	ObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_Pawn));
	ObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_Destructible));
	return UKismetSystemLibrary::SphereOverlapActors(GetWorld(), GetActorLocation(), GrenadeDefinitionData->DetonationRadius, ObjectTypes, nullptr, TArray<AActor*>(), OutOverlappingActors);
}

void AArenaGrenadeBase::ApplyDamageToTarget(const AActor* Target, const FHitResult& HitResult, bool bIsDirectHit) const
{
	if (!HasAuthority())
	{
		return;
	}

	// Use the source captured at launch: the thrower may already be dead by the time the fuse expires.
	UAbilitySystemComponent* InstigatorASC = GetSourceAbilitySystem();
	UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);

	if (!TargetASC || !InstigatorASC || !GrenadeDefinitionData)
	{
		return;
	}

	const EArenaGrenadeDamagePolicy Policy = GrenadeDefinitionData->DamagePolicy;
	if (Policy != EArenaGrenadeDamagePolicy::Unrestricted)
	{
		// A lethal contact can leave the old capsule inside the subsequent explosion.
		// Never apply a second hit to that life or redirect it to a newly possessed avatar.
		const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Target);
		if (Health && (Health->IsDeadOrDying() || Health->GetHealth() <= 0.0f || TargetASC->GetAvatarActor() != Target))
		{
			return;
		}
		const UArenaTeamSubsystem* Teams = GetWorld()->GetSubsystem<UArenaTeamSubsystem>();
		if (!Teams || !Teams->CanCauseDamage(InstigatorASC->GetOwnerActor(), Target, Policy == EArenaGrenadeDamagePolicy::EnemiesAndSelf))
		{
			return;
		}
	}

	FGameplayEffectContextHandle GameplayEffectContextHandle = InstigatorASC->MakeEffectContext();
	GameplayEffectContextHandle.AddHitResult(HitResult, true);
	// The definition asset outlives this Actor, so eliminations can still credit the grenade after it is destroyed.
	GameplayEffectContextHandle.AddSourceObject(GetSourceGrenadeDefinition());

	const float DistanceToCenter = HitResult.Distance;
	const float EffectLevel = FMath::Clamp(DistanceToCenter / GrenadeDefinitionData->DetonationRadius, 0.1f, 1.0f);
	if (const TSubclassOf<UGameplayEffect> ExplosionGameplayEffect = bIsDirectHit ? GrenadeDefinitionData->DirectHitGameplayEffect : GrenadeDefinitionData->ExplosionGameplayEffect)
	{
		FGameplayEffectSpecHandle DamageSpec = InstigatorASC->MakeOutgoingSpec(ExplosionGameplayEffect, EffectLevel, GameplayEffectContextHandle);
		if (DamageSpec.IsValid())
		{
			if (bIsDirectHit)
			{
				DamageSpec.Data->AddDynamicAssetTag(ArenaGameplayTags::DamageType_Grenade_DirectHit);
			}
			InstigatorASC->ApplyGameplayEffectSpecToTarget(*DamageSpec.Data.Get(), TargetASC);
		}
	}
}

bool AArenaGrenadeBase::TryTraversePortal(const FHitResult& Hit, FVector& FlightVelocity)
{
	AActor* Portal = Hit.GetActor();
	if (!HasAuthority() || !IsValid(Portal) || !Portal->Implements<UArenaGrenadePortal>() ||
		!GrenadeDefinitionData || bDetonationFired || FlightVelocity.IsNearlyZero())
	{
		return false;
	}

	FVector ExitLocation = FVector::ZeroVector;
	FVector ExitDirection = FVector::ZeroVector;
	if (!IArenaGrenadePortal::Execute_RouteGrenade(Portal, this, Hit.GetComponent(), ExitLocation, ExitDirection) ||
		ExitLocation.ContainsNaN() || ExitDirection.ContainsNaN() || !ExitDirection.Normalize())
	{
		return false;
	}

	// The original teleporter launches grenades along its exit arrow at half their incoming speed.
	if (!SetActorLocationAndRotation(ExitLocation, ExitDirection.Rotation(), false, nullptr, ETeleportType::TeleportPhysics))
	{
		return false;
	}
	LastSurfaceHit.Reset();
	FlightVelocity = ExitDirection * (0.5 * FlightVelocity.Size());
	MulticastPortalExit(FRepMovement::RebaseOntoZeroOrigin(ExitLocation, this), FlightVelocity);
	ForceNetUpdate();
	return true;
}

void AArenaGrenadeBase::MulticastPortalExit_Implementation(FVector_NetQuantize10 ExitLocation, FVector_NetQuantize10 ExitVelocity)
{
	if (HasAuthority() || bDetonationFired)
	{
		return;
	}

	// A fast projectile can already be well beyond the exit when regular movement replication catches up.
	FRepMovement& Movement = GetReplicatedMovement_Mutable();
	Movement.Location = ExitLocation;
	Movement.Rotation = ExitVelocity.Rotation();
	Movement.LinearVelocity = ExitVelocity;
	OnRep_ReplicatedMovement();

	if (ProjectileMovementComponent->IsActive())
	{
		ProjectileMovementComponent->Velocity = ExitVelocity;
		ProjectileMovementComponent->UpdateComponentVelocity();
	}
}

void AArenaGrenadeBase::RecordSurfaceHit(const FHitResult& Hit)
{
	const UPrimitiveComponent* HitComponent = Hit.GetComponent();
	if (!HasAuthority() || !HitComponent || !Hit.IsValidBlockingHit())
	{
		return;
	}

	const ECollisionChannel ObjectType = HitComponent->GetCollisionObjectType();
	if (ObjectType == ECC_WorldStatic || ObjectType == ECC_WorldDynamic)
	{
		LastSurfaceHit = Hit;
	}
}

void AArenaGrenadeBase::NotifyHit(UPrimitiveComponent* MyComp, AActor* Other, UPrimitiveComponent* OtherComp,
	bool bSelfMoved, FVector HitLocation, FVector HitNormal, FVector NormalImpulse, const FHitResult& Hit)
{
	if (!GrenadeDefinitionData || bDetonationFired)
	{
		return;
	}

	if (bSelfMoved && TryTraversePortal(Hit, ProjectileMovementComponent->Velocity))
	{
		CastChecked<UArenaGrenadeMovementComponent>(ProjectileMovementComponent)->OnPortalPassed(Hit);
		return;
	}

	RecordSurfaceHit(Hit);

	if (ShouldDetonateOnImpact(Hit))
	{
		UKismetSystemLibrary::K2_ClearTimerHandle(this, ExplosionCountdownTimerHandle);
		DirectHitTarget = Other;
		ApplyDamageToTarget(Other, Hit, true);
		Detonate();
	}
	else
	{
		SpawnActorsOnHit(Hit);
		UGameplayStatics::SpawnSoundAtLocation(this, GrenadeDefinitionData->GrenadeImpactSound, Hit.Location);
	}

	Super::NotifyHit(MyComp, Other, OtherComp, bSelfMoved, HitLocation, HitNormal, NormalImpulse, Hit);
}

void AArenaGrenadeBase::SpawnCosmeticActor()
{
	if (GrenadeDefinitionData->CosmeticActorClass == nullptr || !HasAuthority())
	{
		return;
	}

	SpawnedCosmeticActor = GetWorld()->SpawnActorDeferred<AActor>(GrenadeDefinitionData->CosmeticActorClass, GetActorTransform());
	if (!SpawnedCosmeticActor)
	{
		return;
	}

	// Centered cosmetics take their team from the replicated projectile, never the local viewer.
	if (SpawnedCosmeticActor->IsA<AArenaGrenadeCosmetic>())
	{
		SpawnedCosmeticActor->SetOwner(this);
		SpawnedCosmeticActor->FinishSpawning(GetActorTransform(), true);
		SpawnedCosmeticActor->AttachToActor(this, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		SpawnedCosmeticActor->SetActorEnableCollision(false);
		return;
	}

	SpawnedCosmeticActor->FinishSpawning(FTransform::Identity, true);
	SpawnedCosmeticActor->AttachToActor(this, FAttachmentTransformRules::KeepRelativeTransform);
	SpawnedCosmeticActor->SetActorEnableCollision(false);

	FVector NewRelativeLocation = SpawnedCosmeticActor->GetRootComponent()->GetRelativeLocation();
	NewRelativeLocation.Z -= 10.0f;
	SpawnedCosmeticActor->SetActorRelativeLocation(NewRelativeLocation);
}

void AArenaGrenadeBase::SpawnActorsOnHit(const FHitResult& Hit)
{
	if (!HasAuthority())
	{
		return;
	}

	ProcessEffectActorEntries(FTransform(Hit.ImpactNormal.Rotation(), Hit.ImpactPoint), ESpawnPolicy::SpawnOnHit);
	ProcessSecondaryGrenadeEntries(FTransform(Hit.ImpactNormal.Rotation(), Hit.ImpactPoint), ESpawnPolicy::SpawnOnHit);
}

void AArenaGrenadeBase::SpawnActorsOnDetonation()
{
	if (!HasAuthority())
	{
		return;
	}

	ProcessEffectActorEntries(GetActorTransform(), ESpawnPolicy::SpawnOnDetonation);
	ProcessSecondaryGrenadeEntries(FTransform(GetActorRotation(), GetActorLocation()), ESpawnPolicy::SpawnOnDetonation);
}

void AArenaGrenadeBase::ProcessEffectActorEntries(const FTransform& SpawnTransform, ESpawnPolicy Policy)
{
	if (!HasAuthority())
	{
		return;
	}

	for (const FEffectActorSpawnData& Spawn : GrenadeDefinitionData->EffectActorsToSpawn)
	{
		if (Spawn.SpawnPolicy != Policy || !Spawn.EffectActorClass)
		{
			continue;
		}

		SpawnEffectActor(SpawnTransform, Spawn.EffectActorClass, Spawn.EffectDefinition, Spawn.SpawnCount, Spawn.SpawnRadius);
	}
}

void AArenaGrenadeBase::ProcessSecondaryGrenadeEntries(const FTransform& SpawnTransform, ESpawnPolicy Policy)
{
	if (!HasAuthority())
	{
		return;
	}

	for (const FSecondaryGrenadeSpawnData& Spawn : GrenadeDefinitionData->SecondaryGrenadesToSpawn)
	{
		if (Spawn.SpawnPolicy != Policy || !Spawn.GrenadeDefinitionData)
		{
			continue;
		}

		SpawnSecondaryGrenade(SpawnTransform, Spawn.GrenadeDefinitionData, Spawn.SpawnCount);
	}
}
