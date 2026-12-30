// Copyright Ludens Studio. All Rights Reserved.

#include "ArenaGameplayTags.h"

#include "GameplayTagsManager.h"

namespace ArenaGameplayTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_ActivateFail_ActivationGroup, "Ability.ActivateFail.ActivationGroup", "Ability failed to activate because of its activation group.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Type_Interface_OpenTalentTree, "Ability.Type.Interface.OpenTalentTree", "The local talent tree ability is active.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Gameplay_Progression_CanRefund, "Gameplay.Progression.CanRefund", "Allows training pickups and refunds while the training effect is active.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Gameplay_CombatInputBlocked, "Gameplay.CombatInputBlocked", "Suppress combat commands while a local menu owns input.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Gameplay_Progression_CanShop, "Gameplay.Progression.CanShop", "Grants access to the talent tree while the gameplay effect is active.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_UserMessage_TalentHint, "GameplayCue.UserMessage.TalentHint", "Shows the owner's balance and talent prompt while the cue is active.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Move, "InputTag.Move", "Move input.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_GrenadePrimary, "InputTag.Grenade.Primary", "Throw or recall the primary grenade.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_GrenadeSpecial, "InputTag.Grenade.Special", "Throw or control the secondary grenade.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Mobility, "InputTag.Mobility", "Use the equipped movement ability.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Deploy, "InputTag.Deploy", "Use the equipped deployment ability.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_OpenLoadoutMenu, "InputTag.OpenLoadoutMenu", "Toggle the talent menu.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Jump, "InputTag.Jump", "Jump input.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_LookMouse, "InputTag.LookMouse", "Look input.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_LookGamepad, "InputTag.LookGamepad", "Gamepad look input.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Equip, "InputTag.Equip", "Equip input.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Drop, "InputTag.Drop", "Drop input.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Crouch, "InputTag.Crouch", "Crouch input.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Aim, "InputTag.Aim", "Aim input.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Fire, "InputTag.Fire", "Fire input.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Sprint, "InputTag.Sprint", "Sprint input.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Walk, "InputTag.Walk", "Walk input.")

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Behavior_SurvivesDeath, "Ability.Behavior.SurvivesDeath", "An ability with this type tag should not be canceled due to death.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayEvent_Death, "GameplayEvent.Death", "Event that fires on death. This event only fires on the server.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayEvent_Reset, "GameplayEvent.Reset", "Event that fires once a player reset is executed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayEvent_RequestReset, "GameplayEvent.RequestReset", "Event to request a player's pawn to be instantly replaced with a new one at a valid spawn location.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Status_Death, "Status.Death", "Target has the death status.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Status_Death_Dying, "Status.Death.Dying", "Target has begun the death process.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Status_Death_Dead, "Status.Death.Dead", "Target has finished the death process.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(DamageType_Grenade_AOE, "DamageType.Grenade.AOE", "Damage Tag for Grenade AOE damage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(DamageType_Grenade_DirectHit, "DamageType.Grenade.DirectHit", "Damage Tag for Grenade Direct Hit damage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(DamageType_Grenade_Effect, "DamageType.Grenade.Effect", "Damage Tag for Grenade Effect damage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(DamageType_Persistent, "DamageType.Persistent", "Damage repeatedly applied while the target stays in a lingering hazard. Damage feedback is non-directional.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SetByCaller_IncendiaryDamage, "SetByCaller.Incendiary.Damage", "Per-period damage supplied to the Blueprint incendiary GE.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Grenade_Duration_Message, "Ability.Grenade.Duration.Message", "Tag for grenade ability duration message.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Mobility_Duration_Message, "Ability.Mobility.Duration.Message", "Tag for mobility ability duration message.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Deployment_Duration_Message, "Ability.Deployment.Duration.Message", "Tag for deployment ability duration message.");

	FGameplayTag FindTagByString(const FString& TagString, bool bMatchPartialString)
	{
		const UGameplayTagsManager& Manager = UGameplayTagsManager::Get();
		FGameplayTag Tag = Manager.RequestGameplayTag(FName(*TagString), false);

		if (!Tag.IsValid() && bMatchPartialString)
		{
			FGameplayTagContainer AllTags;
			Manager.RequestAllGameplayTags(AllTags, true);

			for (const FGameplayTag& TestTag : AllTags)
			{
				if (TestTag.ToString().Contains(TagString))
				{
					UE_LOG(LogTemp, Display, TEXT("Could not find exact match for tag [%s] but found partial match on tag [%s]."), *TagString, *TestTag.ToString());
					Tag = TestTag;
					break;
				}
			}
		}

		return Tag;
	}
}
