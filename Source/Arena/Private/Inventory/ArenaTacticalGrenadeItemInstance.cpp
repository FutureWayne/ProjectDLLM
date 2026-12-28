// Copyright Ludens Studio. All Rights Reserved.

#include "Inventory/ArenaTacticalGrenadeItemInstance.h"

#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "GameFramework/Controller.h"
#include "Inventory/ArenaItemGrant.h"
#include "Net/UnrealNetwork.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaTacticalGrenadeItemInstance)

void UArenaTacticalGrenadeItemInstance::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ThisClass, Command, COND_OwnerOnly);
}

UArenaTacticalGrenadeItemInstance* UArenaTacticalGrenadeItemInstance::Find(const APawn* Pawn)
{
	return Cast<UArenaTacticalGrenadeItemInstance>(FindGrantedForPawn(Pawn, TAG_LoadoutType_Grenade_SecondaryGrenade));
}

void UArenaTacticalGrenadeItemInstance::BeginThrow()
{
	// Invalidate the request even if the projectile never becomes controllable.
	if (auto* Controller = GetTypedOuter<AController>(); Controller && Controller->HasAuthority())
	{
		++Command.Revision;
		Controller->ForceNetUpdate();
	}
}

void UArenaTacticalGrenadeItemInstance::TrackGrenade(AArenaTacticalGrenade* Grenade)
{
	// Only the throwing item can claim a projectile. Damage attribution alone never grants control.
	const auto* Controller = GetTypedOuter<AController>();
	auto* Character = Controller ? Cast<AArenaCharacter>(Controller->GetPawn()) : nullptr;
	if (!IsValid(Grenade) || !Grenade->HasAuthority() || !Grenade->Tactical.bSuspend ||
		Grenade->ControlItem.IsValid() || !IsValid(Character) || Grenade->GetInstigator() != Character ||
		Grenade->GetSourceAbilitySystem() != Character->GetAbilitySystemComponent() || Find(Character) != this)
	{
		return;
	}
	const auto* Health = UArenaHealthComponent::FindHealthComponent(Character);
	if (!Health || Health->IsDeadOrDying() || Health->GetHealth() <= 0.0f)
	{
		return;
	}

	if (!ControllingCharacter.IsValid())
	{
		ControllingCharacter = Character;
		Character->OnPawnDeactivated.AddUObject(this, &ThisClass::ResetCommand);
	}
	Grenade->ControlItem = this;
	Command.Target = Grenade;
	UpdateGrenade(Grenade);
}

void UArenaTacticalGrenadeItemInstance::UpdateGrenade(AArenaTacticalGrenade* Grenade)
{
	if (Command.Target == Grenade)
	{
		Command.Action = Grenade->GetAvailableAction();
		++Command.Revision;
		OnRep_Command();
	}
}

void UArenaTacticalGrenadeItemInstance::ReleaseGrenade(AArenaTacticalGrenade* Grenade)
{
	if (Command.Target == Grenade)
	{
		ResetCommand();
	}
}

void UArenaTacticalGrenadeItemInstance::OnRemoved()
{
	ResetCommand();
}

void UArenaTacticalGrenadeItemInstance::ResetCommand()
{
	if (AArenaCharacter* Character = ControllingCharacter.Get())
	{
		Character->OnPawnDeactivated.RemoveAll(this);
	}
	ControllingCharacter.Reset();
	if (Command.Target || Command.Action != EArenaTacticalAction::Throw)
	{
		Command.Target = nullptr;
		Command.Action = EArenaTacticalAction::Throw;
		++Command.Revision;
		OnRep_Command();
	}
}

void UArenaTacticalGrenadeItemInstance::OnRep_Command()
{
	if (auto* Controller = GetTypedOuter<AController>(); Controller && Controller->HasAuthority())
	{
		Controller->ForceNetUpdate();
	}
	NotifyCombatActionChanged();
}
