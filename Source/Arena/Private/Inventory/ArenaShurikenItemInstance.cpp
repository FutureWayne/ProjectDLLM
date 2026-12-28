// Copyright Ludens Studio. All Rights Reserved.

#include "Inventory/ArenaShurikenItemInstance.h"

#include "Character/ArenaCharacter.h"
#include "GameFramework/Controller.h"
#include "Inventory/ArenaItemGrant.h"
#include "Net/UnrealNetwork.h"
#include "Weapon/ArenaReturningShuriken.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaShurikenItemInstance)

void UArenaShurikenItemInstance::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(ThisClass, Command, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, Blades, COND_OwnerOnly);
}

UArenaShurikenItemInstance* UArenaShurikenItemInstance::Find(const APawn* Pawn)
{
	return Cast<UArenaShurikenItemInstance>(FindGrantedForPawn(Pawn, TAG_LoadoutType_Grenade_PrimaryGrenade));
}

void UArenaShurikenItemInstance::OnGranted(APawn* Pawn)
{
	if (auto* Character = Cast<AArenaCharacter>(Pawn); Character && Character->HasAuthority())
	{
		GrantedCharacter = Character;
		Character->OnPawnDeactivated.AddUObject(this, &ThisClass::ClearVolley);
	}
}

void UArenaShurikenItemInstance::OnRemoved()
{
	if (AArenaCharacter* Character = GrantedCharacter.Get())
	{
		Character->OnPawnDeactivated.RemoveAll(this);
	}
	ClearVolley();
	GrantedCharacter.Reset();
}

AArenaReturningShuriken* UArenaShurikenItemInstance::GetActiveShuriken() const
{
	for (AArenaReturningShuriken* Blade : Blades)
	{
		if (IsValid(Blade))
		{
			return Blade;
		}
	}
	return nullptr;
}

bool UArenaShurikenItemInstance::BeginBladeVolley()
{
	if (!GrantedCharacter.IsValid() || Command.Action != EArenaBladeAction::Throw)
	{
		return false;
	}

	++Command.Volley;
	bBonusGranted = false;
	RefreshCommand();
	return true;
}

void UArenaShurikenItemInstance::TrackShuriken(AArenaReturningShuriken* Blade)
{
	if (GrantedCharacter.IsValid() && IsValid(Blade) && Blade->GetInstigator() == GrantedCharacter.Get() && Blade->CanRecall())
	{
		Blade->SetVolleyOwner(this);
		Blades.AddUnique(Blade);
		RefreshCommand();
	}
}

void UArenaShurikenItemInstance::ReleaseShuriken(AArenaReturningShuriken* Blade, bool bCaught)
{
	if (GrantedCharacter.IsValid() && Blades.RemoveSingleSwap(Blade) > 0)
	{
		if (bCaught && !bBonusGranted)
		{
			bBonusGranted = true;
			bBonusReady = true;
		}
		RefreshCommand();
	}
}

void UArenaShurikenItemInstance::RecallVolley()
{
	if (GrantedCharacter.IsValid() && Command.Action == EArenaBladeAction::Recall)
	{
		for (AArenaReturningShuriken* Blade : Blades)
		{
			if (IsValid(Blade) && Blade->GetInstigator() == GrantedCharacter.Get() && !Blade->IsReturning())
			{
				Blade->RequestRecall();
			}
		}
		RefreshCommand();
	}
}

void UArenaShurikenItemInstance::ConsumeBonus()
{
	if (GrantedCharacter.IsValid() && bBonusReady)
	{
		bBonusReady = false;
		RefreshCommand();
	}
}

void UArenaShurikenItemInstance::OnConfigurationReset()
{
	if (GrantedCharacter.IsValid())
	{
		// Configuration resets keep the blades in flight, but revoke this volley's reward.
		bBonusGranted = true;
		bBonusReady = false;
		RefreshCommand();
	}
}

void UArenaShurikenItemInstance::ClearVolley()
{
	++Command.Volley;
	bBonusReady = false;
	bBonusGranted = false;
	const TArray<TObjectPtr<AArenaReturningShuriken>> Previous = MoveTemp(Blades);
	for (AArenaReturningShuriken* Blade : Previous)
	{
		if (IsValid(Blade))
		{
			Blade->Destroy();
		}
	}
	RefreshCommand();
}

void UArenaShurikenItemInstance::RefreshCommand()
{
	const EArenaBladeAction Previous = Command.Action;
	if (bBonusReady)
	{
		Command.Action = EArenaBladeAction::Bonus;
	}
	else if (Blades.ContainsByPredicate([](const AArenaReturningShuriken* Blade)
	{
		return IsValid(Blade) && !Blade->IsReturning();
	}))
	{
		Command.Action = EArenaBladeAction::Recall;
	}
	else
	{
		Command.Action = GetActiveShuriken() ? EArenaBladeAction::Wait : EArenaBladeAction::Throw;
	}

	if (Previous != Command.Action)
	{
		++Command.Revision;
		OnRep_Command();
	}
	if (AController* Controller = GetTypedOuter<AController>())
	{
		Controller->ForceNetUpdate();
	}
}

void UArenaShurikenItemInstance::OnRep_Command()
{
	NotifyCombatActionChanged();
}
