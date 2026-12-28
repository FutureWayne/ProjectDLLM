// Copyright Ludens Studio. All Rights Reserved.

#include "Weapon/ArenaGrenadeCosmetic.h"

#include "Misc/App.h"
#include "System/ArenaSystemStatics.h"
#include "Teams/ArenaTeamAgentInterface.h"
#include "UI/ArenaUIColorLibrary.h"
#include "Weapon/ArenaGrenadeBase.h"

void AArenaGrenadeCosmetic::BeginPlay()
{
	Super::BeginPlay();
	RefreshTeamSource();
}

void AArenaGrenadeCosmetic::OnRep_Owner()
{
	Super::OnRep_Owner();

	if (HasActorBegunPlay())
	{
		RefreshTeamSource();
	}
}

void AArenaGrenadeCosmetic::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopObservingTeam();
	Super::EndPlay(EndPlayReason);
}

void AArenaGrenadeCosmetic::RefreshTeamSource()
{
	StopObservingTeam();

	if (GetNetMode() == NM_DedicatedServer || !FApp::CanEverRender())
	{
		return;
	}

	AActor* Source = GetOwner();
	if (const AArenaGrenadeBase* Projectile = Cast<AArenaGrenadeBase>(Source))
	{
		ApplyTeam(Projectile->GetThrowerTeamId());
		return;
	}

	if (IArenaTeamAgentInterface* Wielder = Cast<IArenaTeamAgentInterface>(Source))
	{
		if (FOnArenaTeamIndexChangedDelegate* Changed = Wielder->GetOnTeamIndexChangedDelegate())
		{
			ObservedWielder = Source;
			Changed->AddDynamic(this, &ThisClass::OnWielderTeamChanged);
		}
		ApplyTeam(GenericTeamIdToInteger(Wielder->GetGenericTeamId()));
		return;
	}

	ApplyTeam(INDEX_NONE);
}

void AArenaGrenadeCosmetic::StopObservingTeam()
{
	if (IArenaTeamAgentInterface* Wielder = Cast<IArenaTeamAgentInterface>(ObservedWielder.Get()))
	{
		if (FOnArenaTeamIndexChangedDelegate* Changed = Wielder->GetOnTeamIndexChangedDelegate())
		{
			Changed->RemoveDynamic(this, &ThisClass::OnWielderTeamChanged);
		}
	}
	ObservedWielder.Reset();
}

void AArenaGrenadeCosmetic::OnWielderTeamChanged(UObject* TeamAgent, int32 PreviousTeamId, int32 NewTeamId)
{
	ApplyTeam(NewTeamId);
}

void AArenaGrenadeCosmetic::ApplyTeam(int32 TeamId)
{
	const FLinearColor FactionColor = UArenaUIColorLibrary::GetTeamColor(TeamId, EArenaFactionColorRole::Primary);
	UArenaSystemStatics::SetColorParameterValueOnAllMeshComponents(this, TEXT("FactionColor"), FactionColor, false);
}
