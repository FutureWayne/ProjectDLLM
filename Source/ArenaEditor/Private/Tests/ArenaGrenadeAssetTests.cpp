// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.h"
#include "AbilitySystem/ArenaAbilitySet.h"
#include "Animation/AnimMontage.h"
#include "Engine/Blueprint.h"
#include "Equipment/ArenaEquipmentDefinition.h"
#include "Equipment/ArenaEquipmentInstance.h"
#include "GameFramework/Actor.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaItemGrant.h"
#include "Inventory/InventoryFragment_AddAbilitySet.h"
#include "Inventory/InventoryFragment_EquippableItem.h"
#include "K2Node_CallFunction.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGrenadeBlueprintTest, "Arena.Grenade.Assets.Blueprints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaGrenadeBlueprintTest::RunTest(const FString& Parameters)
{
	const TCHAR* Blueprints[] =
	{
		TEXT("/Game/Blueprints/AbilitySystem/Abilities/Grenade_New/GA_GrenadeTossingInstant"),
		TEXT("/Game/Blueprints/AbilitySystem/Abilities/Grenade_New/GA_GrenadeTossingWithADS"),
		TEXT("/Game/UI/Hud/GrenadeBar/W_GrenadeCooldownSlot")
	};
	for (const TCHAR* Path : Blueprints)
	{
		UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, Path);
		if (!TestNotNull(Path, Blueprint))
		{
			continue;
		}
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave);
		TestTrue(FString::Printf(TEXT("Production blueprint compiles: %s"), Path), Blueprint->Status == BS_UpToDate);
		TArray<UEdGraph*> Graphs;
		Blueprint->GetAllGraphs(Graphs);
		TSet<FName> Calls;
		for (const UEdGraph* Graph : Graphs)
		{
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				if (const auto* Call = Cast<UK2Node_CallFunction>(Node))
				{
					Calls.Add(Call->FunctionReference.GetMemberName());
				}
			}
		}
		TestFalse(TEXT("Neither throw nor cooldown display resolves a cosmetic"),
			Calls.Contains(TEXT("GetAssociatedEquipment")) || Calls.Contains(TEXT("GetEquipmentInstancesOfType")) ||
			Calls.Contains(TEXT("ListenForEquipmentChange")) || Calls.Contains(TEXT("GetInstigator")));
		if (Blueprint->GeneratedClass && Blueprint->GeneratedClass->IsChildOf(UArenaGameplayAbility_GrenadeFire::StaticClass()))
		{
			TestTrue(TEXT("The throw graph still reads its cast definition and spawns via GAS"),
				Calls.Contains(TEXT("GetGrenadeDefinitionData")) && Calls.Contains(TEXT("SpawnGrenade")));
		}
		else
		{
			TestTrue(TEXT("Cooldown cards query the current inventory slot"), Calls.Contains(TEXT("FindItemForCooldownSlot")));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGrenadeGrantAssetsTest, "Arena.Grenade.Assets.InventoryGrants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaGrenadeGrantAssetsTest::RunTest(const FString& Parameters)
{
	for (bool bPrimary : {true, false})
	{
		const TCHAR* Path = bPrimary ?
			TEXT("/Game/Blueprints/Weapon/Grenade/PrimaryGrenade/ShurikenGrenade/ID_ShurikenGrenade.ID_ShurikenGrenade_C") :
			TEXT("/Game/Blueprints/Weapon/Grenade/SecondaryGrenade/NormalGrenade/ID_NormalGrenade.ID_NormalGrenade_C");
		UClass* ItemClass = LoadClass<UArenaInventoryItemDefinition>(nullptr, Path);
		const FGameplayTag Slot = bPrimary ? TAG_LoadoutType_Grenade_PrimaryGrenade : TAG_LoadoutType_Grenade_SecondaryGrenade;
		FArenaItemGrant Grant;
		if (!TestTrue(TEXT("Production item resolves a single compatible grenade grant"), Grant.Resolve(ItemClass, Slot) && Grant.AbilitySet))
		{
			continue;
		}
		TestEqual(TEXT("Direct ability set"), Grant.AbilitySet->GetFName(), FName(bPrimary ? TEXT("DA_GrenadePrimary") : TEXT("DA_GrenadeSecondary")));
		const UClass* Ability = Grant.AbilitySet->GetAbilityGrants()[0].Ability.Get();
		TestEqual(TEXT("Production throw graph"), Ability->GetFName(),
			FName(bPrimary ? TEXT("GA_GrenadeTossingInstant_C") : TEXT("GA_GrenadeTossingWithADS_C")));

		const UAnimMontage* Montage = Grant.Grenade ? Grant.Grenade->ThrowMontage.Get() : nullptr;
		const FAnimTrack* Track = Montage ? Montage->GetAnimationData(TEXT("UpperBody")) : nullptr;
		if (TestTrue(TEXT("The equipped throw has an upper-body animation"), Track && Track->AnimSegments.Num() == 1))
		{
			const UAnimSequenceBase* Sequence = Track->AnimSegments[0].GetAnimReference();
			TestEqual(TEXT("The disc flick and grenade lob use separate hand-specific sequences"), GetFNameSafe(Sequence),
				FName(bPrimary ? TEXT("A_DiscFlick_L") : TEXT("MM_Rifle_GrenadeToss_R")));
		}

		auto* Item = NewObject<UArenaInventoryItemDefinition>(GetTransientPackage(), ItemClass);
		const auto* Cosmetic = Cast<UInventoryFragment_EquippableItem>(Item->FindFragmentByClass(UInventoryFragment_EquippableItem::StaticClass()));
		const auto* Definition = Cosmetic ? Cosmetic->EquipmentDefinition.GetDefaultObject() : nullptr;
		if (TestTrue(TEXT("Production WID uses the generic cosmetic instance and one attachment"),
			Definition && Definition->InstanceType == UArenaEquipmentInstance::StaticClass() && Definition->ActorsToSpawn.Num() == 1))
		{
			const auto& Attachment = Definition->ActorsToSpawn[0];
			const AActor* Actor = Attachment.ActorToSpawn.GetDefaultObject();
			TestTrue(TEXT("The replicated cosmetic uses the left hand for the disc and the right hand for the grenade"),
				Actor && Actor->GetIsReplicated() && !Actor->bOnlyRelevantToOwner &&
				Attachment.AttachSocket == (bPrimary ? TEXT("Toss_l") : TEXT("Toss_r")));
		}

		const int32 DirectIndex = Item->Fragments.IndexOfByPredicate([](const UArenaInventoryItemFragment* Fragment)
		{
			return Fragment && Fragment->IsA<UInventoryFragment_AddAbilitySet>();
		});
		if (!TestTrue(TEXT("The ID contains the direct grant"), DirectIndex != INDEX_NONE))
		{
			continue;
		}
		UArenaInventoryItemFragment* Direct = Item->Fragments[DirectIndex];
		Item->Fragments.RemoveAt(DirectIndex);
		TestFalse(TEXT("The WID cannot replace a missing item grant"), Grant.Resolve(*Item, Slot));
		Item->Fragments.Add(Direct);
		Item->Fragments.Add(Direct);
		TestFalse(TEXT("Duplicate direct fragments fail before any grant"), Grant.Resolve(*Item, Slot));
		Item->Fragments.Pop();
		Item->Fragments.RemoveAll([Cosmetic](const UArenaInventoryItemFragment* Fragment)
		{
			return Fragment == Cosmetic;
		});
		TestTrue(TEXT("The item contract works without an equippable fragment"), Grant.Resolve(*Item, Slot));
	}
	return true;
}

#endif
