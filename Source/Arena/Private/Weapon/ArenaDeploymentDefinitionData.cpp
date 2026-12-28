// Copyright Ludens Studio. All Rights Reserved.


#include "Weapon/ArenaDeploymentDefinitionData.h"

#include "AIController.h"
#include "GameFramework/Character.h"
#include "Weapon/ArenaGrenadeBase.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

bool UArenaDeploymentDefinitionData::SupportsDeploymentAbility() const
{
	if (!DeployActor || LifetimeSeconds <= 0.0f)
	{
		return false;
	}
	if (Behavior == EArenaDeploymentBehavior::Barrier)
	{
		return BarrierRadius > 0.0f;
	}
	if (!Payload || !Payload->GrenadeClass || TravelSpeed <= 0.0f)
	{
		return false;
	}
	if (Behavior == EArenaDeploymentBehavior::Pursuit)
	{
		return DeployActor->IsChildOf(ACharacter::StaticClass()) && DeployActorController &&
			DeployActorController->IsChildOf(AAIController::StaticClass()) && PounceDistance > 0.0f && PounceSeconds > 0.0f;
	}
	return Behavior == EArenaDeploymentBehavior::Bombardment && DropInterval > 0.0f && DropCount > 0 &&
		DropCount <= 64 && LifetimeSeconds >= DropCount * DropInterval && TargetRange > 0.0f;
}

#if WITH_EDITOR
EDataValidationResult UArenaDeploymentDefinitionData::IsDataValid(class FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);

	if (DeployActor == nullptr)
	{
		Context.AddError(NSLOCTEXT("Arena", "DeployActorClassNotSet", "Deploy Actor is not set."));
		Result = EDataValidationResult::Invalid;
	}
	
	if (Behavior != EArenaDeploymentBehavior::Blueprint && !SupportsDeploymentAbility())
	{
		Context.AddError(NSLOCTEXT("Arena", "InvalidMatchDeployment", "Check the deployment actor, controller, payload and behavior timing."));
		Result = EDataValidationResult::Invalid;
	}
	return Result;
}
#endif


