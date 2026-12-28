// Copyright Ludens Studio. All Rights Reserved.


#include "Equipment/ArenaEquipmentInstance.h"

#include "NativeGameplayTags.h"
#include "Character/ArenaCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Equipment/ArenaEquipmentDefinition.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Net/UnrealNetwork.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaEquipmentInstance)

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Arena_Equipment_Message_EquipmentChanged, "Arena.Equipment.Message.EquipmentChanged");

UArenaEquipmentInstance::UArenaEquipmentInstance(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}

UWorld* UArenaEquipmentInstance::GetWorld() const
{
	if (APawn* OwningPawn = GetPawn())
	{
		return OwningPawn->GetWorld();
	}
	else
	{
		return nullptr;
	}
}

void UArenaEquipmentInstance::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ThisClass, SpawnedActors);
}

APawn* UArenaEquipmentInstance::GetPawn() const
{
	return Cast<APawn>(GetOuter());
}

APawn* UArenaEquipmentInstance::GetTypedPawn(const TSubclassOf<APawn>& PawnType) const
{
	APawn* Result = nullptr;
	if (UClass* ActualPawnType = PawnType)
	{
		if (GetOuter()->IsA(ActualPawnType))
		{
			Result = Cast<APawn>(GetOuter());
		}
	}

	return Result;
}

void UArenaEquipmentInstance::SpawnEquipmentActors(const TArray<FArenaEquipmentActorToSpawn>& ActorsToSpawn)
{
	if (APawn* OwningPawn = GetPawn())
	{
		USceneComponent* AttachTarget = OwningPawn->GetRootComponent();
		if (AArenaCharacter* Char = Cast<AArenaCharacter>(OwningPawn))
		{
			AttachTarget = Char->GetDisplayMesh();
		}

		if (!OwningPawn->HasAuthority() || !IsValid(AttachTarget) || !GetWorld())
		{
			return;
		}
		for (const FArenaEquipmentActorToSpawn& SpawnInfo : ActorsToSpawn)
		{
			const UClass* ActorType = SpawnInfo.ActorToSpawn.Get();
			if (!IsValid(ActorType) || ActorType->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				continue;
			}

			AActor* NewActor = GetWorld()->SpawnActorDeferred<AActor>(SpawnInfo.ActorToSpawn, FTransform::Identity, OwningPawn);
			if (!IsValid(NewActor))
			{
				continue;
			}
			NewActor->FinishSpawning(FTransform::Identity, true);
			if (!IsValid(NewActor))
			{
				continue;
			}
			NewActor->SetActorRelativeTransform(SpawnInfo.AttachTransform);
			if (!NewActor->AttachToComponent(AttachTarget, FAttachmentTransformRules::KeepRelativeTransform, SpawnInfo.AttachSocket))
			{
				NewActor->Destroy();
				continue;
			}
			SpawnedActors.Add(NewActor);
		}
	}
}

void UArenaEquipmentInstance::DestroyEquipmentActors()
{
	for (AActor* Actor : SpawnedActors)
	{
		if (IsValid(Actor))
		{
			Actor->Destroy();
		}
	}
	SpawnedActors.Reset();
}

void UArenaEquipmentInstance::OnEquipped()
{
	K2_OnEquipped();
	NotifyEquipmentChanged();
}

void UArenaEquipmentInstance::OnUnequipped()
{
	K2_OnUnequipped();
}

void UArenaEquipmentInstance::NotifyEquipmentChanged()
{
	if (!UGameplayMessageSubsystem::HasInstance(GetPawn()))
	{
		return;
	}
	FArenaEquipmentChangedMessage Message;
	Message.Owner = GetPawn();
	Message.EquipmentInstance = this;
	
	UGameplayMessageSubsystem& MessageSystem = UGameplayMessageSubsystem::Get(GetPawn());
	MessageSystem.BroadcastMessage(TAG_Arena_Equipment_Message_EquipmentChanged, Message);
}
