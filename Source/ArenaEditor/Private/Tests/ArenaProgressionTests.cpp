// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Ability/ArenaGameplayAbility_Dash.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_Deploy.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_Roll.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_OpenMenu.h"
#include "AbilitySystem/ArenaAbilitySet.h"
#include "AbilitySystem/ArenaGameplayAbility.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "Actor/ArenaGroundAreaDefinition.h"
#include "ArenaGameplayTags.h"
#include "Blueprint/WidgetTree.h"
#include "GameplayEffect.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Inventory/ArenaItemGrant.h"
#include "Player/ArenaPlayerController.h"
#include "UI/ArenaCombatUISettings.h"
#include "Inventory/InventoryFragment_AddAbilitySet.h"
#include "Inventory/InventoryFragment_DeployDef.h"
#include "Inventory/InventoryFragment_GrenadeDef.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "NiagaraSystem.h"
#include "Player/ArenaPlayerState.h"
#include "Player/ArenaProgressionComponent.h"
#include "Player/ArenaProgressionDefinition.h"
#include "System/ArenaSystemStatics.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/Widget/ArenaTalentScreen.h"
#include "UObject/UnrealType.h"
#include "Weapon/ArenaDeploymentDefinitionData.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Weapon/ArenaReturningShuriken.h"
#include "Weapon/ArenaTacticalGrenade.h"
#include "WidgetBlueprint.h"

namespace ArenaProgressionTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	FArenaStartingLoadout GetStartingLoadout()
	{
		const UClass* Controller = LoadClass<AArenaPlayerController>(nullptr,
			TEXT("/Game/Blueprints/PlayerController/B_ArenaPlayerController.B_ArenaPlayerController_C"));
		const auto* Inventory = Controller ? Cast<UArenaInventoryManagerComponent>(
			Controller->GetDefaultObject()->GetDefaultSubobjectByName(TEXT("InventoryManagerComponent"))) : nullptr;
		return Inventory ? Inventory->StartingLoadout : FArenaStartingLoadout();
	}

	const UArenaProgressionDefinition* LoadTree(FAutomationTestBase& Test)
	{
		UClass* PlayerState = LoadClass<AArenaPlayerState>(nullptr, TEXT("/Game/Blueprints/Game/PlayerState/B_ArenaPlayerState.B_ArenaPlayerState_C"));
		const UArenaProgressionComponent* Progression = PlayerState ? GetDefault<AArenaPlayerState>(PlayerState)->GetProgression() : nullptr;
		const UArenaProgressionDefinition* Tree = Progression ? Progression->GetDefinition() : nullptr;
		if (!Test.TestTrue(TEXT("The production PlayerState component references a valid progression asset"), Tree && Tree->IsConfigured() && Tree->SupportsLoadout(GetStartingLoadout())))
		{
			return nullptr;
		}
		return Tree;
	}

	template<typename T>
	const T* Fragment(TSubclassOf<UArenaInventoryItemDefinition> Item)
	{
		const auto* Defaults = Item ? GetDefault<UArenaInventoryItemDefinition>(Item) : nullptr;
		return Defaults ? Cast<T>(Defaults->FindFragmentByClass(T::StaticClass())) : nullptr;
	}

	void Paths(const UArenaProgressionDefinition* Tree, EArenaTalentSlot Slot, const TArray<FName>& Owned, TArray<TArray<FName>>& Leaves)
	{
		bool bLeaf = true;
		for (const FArenaTalentNode& Node : Tree->Nodes)
		{
			if (Node.Slot == Slot && Tree->Evaluate(Node.Id, Owned, MAX_int32) == EArenaPurchaseResult::Available)
			{
				bLeaf = false;
				TArray<FName> Next = Owned;
				Next.Add(Node.Id);
				Paths(Tree, Slot, Next, Leaves);
			}
		}
		if (bLeaf)
		{
			Leaves.Add(Owned);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionContentTest, "Arena.Progression.Content.ProductionTree", ArenaProgressionTests::Flags)

bool FArenaProgressionContentTest::RunTest(const FString& Parameters)
{
	const UArenaProgressionDefinition* Tree = ArenaProgressionTests::LoadTree(*this);
	const FArenaStartingLoadout BaseKit = ArenaProgressionTests::GetStartingLoadout();
	if (!Tree)
	{
		return false;
	}

	using S = EArenaTalentSlot;
	TestEqual(TEXT("Paid nodes"), Tree->Nodes.Num(), 31);
	const UArenaAbilitySet* PlayerSet = LoadObject<UArenaAbilitySet>(nullptr, TEXT("/Game/Blueprints/AbilitySystem/Data/DA_PlayerAbilitySet.DA_PlayerAbilitySet"));
	if (!TestNotNull(TEXT("Default player set"), PlayerSet))
	{
		return false;
	}
	UClass* ChamberClass = LoadClass<UGameplayEffect>(nullptr,
		TEXT("/Game/Blueprints/AbilitySystem/GameplayEffects/GE_RespawnChamber.GE_RespawnChamber_C"));
	if (!TestNotNull(TEXT("Production respawn chamber effect"), ChamberClass))
	{
		return false;
	}
	const UGameplayEffect* Chamber = GetDefault<UGameplayEffect>(ChamberClass);
	TestTrue(TEXT("Chamber effect lasts until removal"), Chamber->DurationPolicy == EGameplayEffectDurationType::Infinite);
	TestTrue(TEXT("The chamber GE grants the shopping tag directly"),
		Chamber->GetGrantedTags().HasTagExact(ArenaGameplayTags::Gameplay_Progression_CanShop));
	TestTrue(TEXT("The same chamber GE grants damage immunity"), Chamber->GetGrantedTags().HasTagExact(TAG_Gameplay_DamageImmunity));

	const FGameplayTag ShopInput = FGameplayTag::RequestGameplayTag(TEXT("InputTag.OpenLoadoutMenu"));
	int32 ShopInputCount = 0;
	TSet<FName> Granted;
	for (const FArenaAbilitySet_GameplayAbility& Grant : PlayerSet->GetAbilityGrants())
	{
		if (TestNotNull(TEXT("Every default ability resolves"), Grant.Ability.Get()))
		{
			Granted.Add(Grant.Ability->GetFName());
		}
		if (Grant.InputTag == ShopInput)
		{
			++ShopInputCount;
			const auto* Ability = Grant.Ability ? Cast<UArenaGameplayAbility_OpenMenu>(Grant.Ability->GetDefaultObject()) : nullptr;
			if (TestNotNull(TEXT("The H binding grants the talent tree ability"), Ability))
			{
				TestTrue(TEXT("The menu opens once per press"), Ability->GetActivationPolicy() == EArenaAbilityActivationPolicy::OnInputTriggered);
				TestTrue(TEXT("The menu is local to the owner"), Ability->GetNetExecutionPolicy() == EGameplayAbilityNetExecutionPolicy::LocalOnly);
				TestTrue(TEXT("Each owner has one menu ability instance"), Ability->GetInstancingPolicy() == EGameplayAbilityInstancingPolicy::InstancedPerActor);
			}
		}
	}
	TestEqual(TEXT("Exactly one default ability handles H"), ShopInputCount, 1);
	TestFalse(TEXT("Default grants exclude free selection"), Granted.Contains(TEXT("GA_OpenLoadoutMenu_C")));
	TestFalse(TEXT("Default grants exclude obsolete drop weapon"), Granted.Contains(TEXT("GA_DropWeapon_C")));
	TestFalse(TEXT("Default grants exclude quick slot switching"), Granted.Contains(TEXT("GA_QuickSlots_C")));
	for (FName Shared : {FName(TEXT("GA_Hero_Death_C")), FName(TEXT("GA_AutoRespawn_C")), FName(TEXT("ArenaGameplayAbility_Reset")),
		FName(TEXT("GA_ExternalForceObserver_C")), FName(TEXT("GA_ShowScoreBoard_C"))})
	{
		TestTrue(FString::Printf(TEXT("Default player set retains %s"), *Shared.ToString()), Granted.Contains(Shared));
	}
	TestNull(TEXT("Blueprints cannot replace the entire kit"), UArenaSystemStatics::StaticClass()->FindFunctionByName(TEXT("AddLoadoutToInventory")));
	TestNull(TEXT("Blueprints cannot clear the entire kit"), UArenaSystemStatics::StaticClass()->FindFunctionByName(TEXT("ClearInventory")));
	TestNull(TEXT("Loadout grants are not exposed through system statics"), UArenaSystemStatics::StaticClass()->FindFunctionByName(TEXT("GrantLoadoutItems")));

	TestEqual(TEXT("Kill points"), Tree->KillAward, 2);
	TestEqual(TEXT("Death points"), Tree->DeathAward, 1);
	TestTrue(TEXT("Opening kit contains no Shift or Q item"), !Tree->Resolve(S::Mobility, {}, BaseKit).Item && !Tree->Resolve(S::Deployment, {}, BaseKit).Item);
	const auto* Primary = ArenaProgressionTests::Fragment<UInventoryFragment_GrenadeDef>(BaseKit.PrimaryItem);
	const auto* Secondary = ArenaProgressionTests::Fragment<UInventoryFragment_GrenadeDef>(BaseKit.SecondaryItem);
	const UArenaGrenadeDefinitionData* Blade = Primary ? Primary->GetGrenadeDefinitionData() : nullptr;
	const UArenaGrenadeDefinitionData* Normal = Secondary ? Secondary->GetGrenadeDefinitionData() : nullptr;
	if (!TestTrue(TEXT("Both grenade fragments provide the opening kit"), Blade && Normal &&
		Blade == Tree->Resolve(S::Primary, {}, BaseKit).Grenade && Normal == Tree->Resolve(S::Secondary, {}, BaseKit).Grenade))
	{
		return false;
	}
	TestTrue(TEXT("Single low-drop impact blade"), Blade->GetFName() == TEXT("DA_TDM_Blade") &&
		Blade->ProjectileSpeed == 5500.0f && Blade->GravityScale == 0.2f &&
		!Blade->bShouldBounce && Blade->GrenadeAbilityCooldownTime == 2.5f && Blade->BurstFireCount == 1 && Blade->SpreadFireCount == 1 &&
		Blade->GrenadeClass->IsChildOf(AArenaReturningShuriken::StaticClass()) && Blade->ImpactDetonationPolicy.HasTagExact(TAG_DetonationPolicy_OnImpact));
	TestTrue(TEXT("The opening blade also supports a single unmodified bonus throw"),
		Blade->Shuriken.BounceLimit == 0 && Blade->Shuriken.PierceEnemies == 0 && !Blade->Shuriken.bManualRecall && !Blade->Shuriken.bCatchBonus);
	TestTrue(TEXT("Normal grenade has a timed fuse independent of contact"), Normal->GetFName() == TEXT("DA_TDM_Normal") &&
		Normal->GrenadeClass->IsChildOf(AArenaTacticalGrenade::StaticClass()) &&
		Normal->TimeBeforeExplosion == 3.5f && Normal->DetonationRadius == 500.0f && Normal->GrenadeAbilityCooldownTime == 4.5f &&
		Normal->bShouldBounce && Normal->ImpactDetonationPolicy.IsEmpty());
	const auto* Settings = GetDefault<UArenaCombatUISettings>();
	TestNotNull(TEXT("HUD widget is configured"), Settings->HintClass.LoadSynchronous());
	UClass* ScreenClass = Settings->ScreenClass.LoadSynchronous();
	if (!ScreenClass)
	{
		AddError(TEXT("Missing talent screen"));
		return false;
	}
	const UWidgetBlueprint* Screen = Cast<UWidgetBlueprint>(ScreenClass->ClassGeneratedBy);
	if (!TestTrue(TEXT("Authored CommonUI talent screen"), Screen && Screen->WidgetTree && Screen->Status != BS_Error))
	{
		return false;
	}
	for (const FArenaTalentNode& Node : Tree->Nodes)
	{
		const FName Button(*(TEXT("Node_") + Node.Id.ToString()));
		const FName Indicator(*(TEXT("Status_") + Node.Id.ToString()));
		TestNotNull(FString::Printf(TEXT("NavBlade %s"), *Button.ToString()), Cast<UArenaMenuNavButton>(Screen->WidgetTree->FindWidget(Button)));
		TestNotNull(FString::Printf(TEXT("State indicator %s"), *Indicator.ToString()), Screen->WidgetTree->FindWidget(Indicator));
	}
	TestNotNull(TEXT("Action bar"), Screen->WidgetTree->FindWidget(TEXT("BottomBar")));
	TestNotNull(TEXT("Award rule"), Screen->WidgetTree->FindWidget(TEXT("ScoreRule")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionAssetValidationTest, "Arena.Progression.Content.DependencyValidation", ArenaProgressionTests::Flags)

bool FArenaProgressionAssetValidationTest::RunTest(const FString& Parameters)
{
	const UArenaProgressionDefinition* Tree = ArenaProgressionTests::LoadTree(*this);
	const FArenaStartingLoadout BaseKit = ArenaProgressionTests::GetStartingLoadout();
	if (!Tree)
	{
		return false;
	}

	using S = EArenaTalentSlot;
	TSet<const UObject*> Resources = {Tree};
	const UArenaGrenadeDefinitionData* Blade = Tree->Resolve(S::Primary, {}, BaseKit).Grenade;
	if (!TestTrue(TEXT("Base blade has a flight actor and trail"), Blade && Blade->CosmeticActorClass && Blade->TrailEffect))
	{
		return false;
	}
	TSet<const UArenaGrenadeDefinitionData*> Grenades = {Blade, Tree->Resolve(S::Secondary, {}, BaseKit).Grenade};
	int32 Unlocks = 0;
	for (const FArenaTalentNode& Node : Tree->Nodes)
	{
		if (Node.GrenadeOverride)
		{
			Grenades.Add(Node.GrenadeOverride);
		}
		for (const auto& Variant : Node.GrenadeVariants)
		{
			Grenades.Add(Variant.Value);
		}
		if (Node.GroundArea)
		{
			Resources.Add(Node.GroundArea);
		}
		if (!Node.Item)
		{
			continue;
		}

		++Unlocks;
		const auto* Grant = ArenaProgressionTests::Fragment<UInventoryFragment_AddAbilitySet>(Node.Item);
		const UArenaAbilitySet* Set = Grant ? Grant->GetAbilitySetToApply() : nullptr;
		const UClass* AbilityClass = UInventoryFragment_LoadoutItemData::GetSlotAbility(UArenaProgressionDefinition::GetSlotTag(Node.Slot), Set);
		if (!TestNotNull(FString::Printf(TEXT("%s item grants a supported skill"), *Node.Id.ToString()), AbilityClass))
		{
			return false;
		}

		const bool bDeploy = Node.Slot == S::Deployment;
		const bool bRoll = Node.Id == TEXT("Roll");
		const UClass* Expected = bDeploy ? UArenaGameplayAbility_Deploy::StaticClass() :
			(bRoll ? UArenaGameplayAbility_Roll::StaticClass() : UArenaGameplayAbility_Dash::StaticClass());
		const FString Skill = bDeploy ? TEXT("Deploy") : Node.Id.ToString();
		TestTrue(TEXT("The item provides the intended ability set and concrete GA"), AbilityClass->IsChildOf(Expected) &&
			Set->GetName() == TEXT("DA_TDM_") + Skill && AbilityClass->GetName() == TEXT("GA_TDM_") + Skill + TEXT("_C"));
		const auto* Ability = GetDefault<UArenaGameplayAbility>(AbilityClass);
		TestTrue(TEXT("Each skill retains local prediction and one instance per player"),
			Ability->GetNetExecutionPolicy() == EGameplayAbilityNetExecutionPolicy::LocalPredicted &&
			Ability->GetInstancingPolicy() == EGameplayAbilityInstancingPolicy::InstancedPerActor);
		const UGameplayEffect* Cooldown = Ability->GetCooldownGameplayEffect();
		const FName CooldownClass = bDeploy ? TEXT("GE_Deploy_Cooldown_C") : (bRoll ? TEXT("GE_DodgeRoll_Cooldown_C") : TEXT("GE_Dash_Cooldown_C"));
		TestTrue(TEXT("The original cooldown GE is linked"), Cooldown && Cooldown->GetClass()->GetFName() == CooldownClass);
		Resources.Add(Ability);

		const auto* Deploy = ArenaProgressionTests::Fragment<UInventoryFragment_DeployDef>(Node.Item);
		const UArenaDeploymentDefinitionData* Data = Deploy ? Deploy->GetDeployDefinitionData() : nullptr;
		if (!bDeploy)
		{
			TestNull(TEXT("Movement skills have no deployment data"), Data);
			continue;
		}
		if (!TestTrue(TEXT("A deployment resolves exactly the item's definition"), Data && Data->SupportsDeploymentAbility() &&
			Data->GetName() == TEXT("DA_TDM_") + Node.Id.ToString() && Tree->Resolve(S::Deployment, {Node.Id}, BaseKit).Deployment == Data))
		{
			return false;
		}
		Resources.Add(Data);
		if (Data->Payload)
		{
			Resources.Add(Data->Payload);
		}
	}

	TestEqual(TEXT("Five item unlocks, all other nodes keep the existing grant"), Unlocks, 5);
	TestEqual(TEXT("Two base definitions, twelve ranks and eight distinct finishers"), Grenades.Num(), 22);
	int32 PrimaryCount = 0;
	for (const UArenaGrenadeDefinitionData* Grenade : Grenades)
	{
		if (!TestNotNull(TEXT("Each grenade route has a definition"), Grenade))
		{
			return false;
		}
		if (Grenade->GrenadeSlotCooldownTag == TAG_GrenadeSlot_1)
		{
			++PrimaryCount;
			TestTrue(FString::Printf(TEXT("%s inherits the primary blast radius and falloff"), *Grenade->GetName()),
				Grenade->DetonationRadius == 200.0f && Grenade->ExplosionGameplayEffect == Blade->ExplosionGameplayEffect &&
				Grenade->DamagePolicy == EArenaGrenadeDamagePolicy::Enemies);
			TestTrue(FString::Printf(TEXT("%s retains the primary disc and faction trail"), *Grenade->GetName()),
				Grenade->CosmeticActorClass == Blade->CosmeticActorClass && Grenade->TrailEffect == Blade->TrailEffect);
		}
		Resources.Add(Grenade);
		if (Grenade->Tactical.GroundArea)
		{
			Resources.Add(Grenade->Tactical.GroundArea);
		}
		if (Grenade->Tactical.Submunition)
		{
			const UArenaGrenadeDefinitionData* Child = Grenade->Tactical.Submunition;
			TestTrue(TEXT("Shards are standalone payloads that cannot split again"),
				!Grenades.Contains(Child) && !Child->Tactical.Submunition && Child->Tactical.SubmunitionCount == 0);
			Resources.Add(Child);
		}
	}
	TestEqual(TEXT("Base blade, six ranks and four primary finishers"), PrimaryCount, 11);
	for (const UObject* Resource : Resources)
	{
		FDataValidationContext Context;
		TestTrue(FString::Printf(TEXT("Data validation succeeds for %s"), *GetPathNameSafe(Resource)),
			IsValid(Resource) && Resource->IsDataValid(Context) == EDataValidationResult::Valid && Context.GetNumErrors() == 0);
		if (const auto* Grenade = Cast<UArenaGrenadeDefinitionData>(Resource))
		{
			TestTrue(TEXT("Damage and team policy are explicit on TDM grenades"),
				Grenade->ExplosionGameplayEffect && Grenade->DamagePolicy != EArenaGrenadeDamagePolicy::Unrestricted);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionPathsTest, "Arena.Progression.Rules.AllBuilds", ArenaProgressionTests::Flags)

bool FArenaProgressionPathsTest::RunTest(const FString& Parameters)
{
	const UArenaProgressionDefinition* Tree = ArenaProgressionTests::LoadTree(*this);
	const FArenaStartingLoadout BaseKit = ArenaProgressionTests::GetStartingLoadout();
	if (!Tree)
	{
		return false;
	}

	using S = EArenaTalentSlot;
	using R = EArenaPurchaseResult;
	TArray<TArray<FName>> Routes[4];
	TSet<FName> Reached;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const S Slot = static_cast<S>(Index);
		ArenaProgressionTests::Paths(Tree, Slot, {}, Routes[Index]);
		TestEqual(TEXT("Number of complete mutually exclusive routes"), Routes[Index].Num(), Index == 3 ? 6 : 4);
		for (const TArray<FName>& Path : Routes[Index])
		{
			TArray<FName> Owned;
			int32 Cost = 0;
			for (FName Id : Path)
			{
				Reached.Add(Id);
				const FArenaTalentNode* Node = Tree->FindNode(Id);
				TestEqual(TEXT("Balance checked after prerequisites"), Tree->Evaluate(Id, Owned, Node->Cost - 1), R::Insufficient);
				TestEqual(TEXT("Exact payment unlocks node"), Tree->Evaluate(Id, Owned, Node->Cost), R::Available);
				if (!Owned.IsEmpty())
				{
					TestEqual(TEXT("Cannot skip ranks"), Tree->Evaluate(Id, {}, 100), R::Prerequisite);
				}
				Cost += Node->Cost;
				Owned.Add(Id);
				TestEqual(TEXT("Cannot repurchase"), Tree->Evaluate(Id, Owned, 100), R::Owned);
				const FArenaTalentBuild Step = Tree->Resolve(Slot, Owned, BaseKit);
				if (Slot == S::Primary || Slot == S::Secondary)
				{
					const UArenaGrenadeDefinitionData* Chosen = Node->GrenadeOverride;
					if (!Node->GrenadeVariants.IsEmpty())
					{
						Chosen = Node->GrenadeVariants.FindRef(Owned[Owned.Num() - 2]);
					}
					const FGameplayTag ExpectedSlot = Slot == S::Primary ? TAG_GrenadeSlot_1 : TAG_GrenadeSlot_2;
					if (!TestTrue(FString::Printf(TEXT("%s selects one complete definition for its own slot"), *Id.ToString()),
						Chosen && Chosen == Step.Grenade && Chosen->GrenadeSlotCooldownTag == ExpectedSlot && Step.Modifiers.IsEmpty() && !Step.GroundArea))
					{
						return false;
					}
					if (Slot == S::Primary)
					{
						const FArenaShurikenSettings& Blade = Chosen->Shuriken;
						const bool bRecall = Owned.Contains(TEXT("Recall1"));
						const int32 ExpectedBounces = bRecall ? 0 : FMath::Min(Owned.Num(), 3);
						TestTrue(TEXT("Each blade rank retains its route's behavior"), Blade.BounceLimit == ExpectedBounces &&
							Blade.bManualRecall == bRecall && Blade.bCatchBonus == Owned.Contains(TEXT("Recall3")) &&
							(Blade.PierceEnemies > 0) == (Owned.Contains(TEXT("Bounce3")) || Owned.Contains(TEXT("Recall2"))));
					}
					else
					{
						const FArenaTacticalGrenadeSettings& Tactical = Chosen->Tactical;
						TestTrue(TEXT("Each tactical rank retains the preceding effects"),
							Tactical.bSuspend == Owned.Contains(TEXT("Air1")) && Tactical.bRemoteDetonation == Owned.Contains(TEXT("Air2")) &&
							Tactical.PullRadiusCm == (Owned.Contains(TEXT("Air3")) ? 300.0f : 0.0f) && Tactical.bStopOnGround == Owned.Contains(TEXT("Trap1")) &&
							Tactical.SensorRadiusCm == (Owned.Contains(TEXT("Trap2")) ? 200.0f : 0.0f) &&
							Tactical.TripwireLengthCm == (Owned.Contains(TEXT("Trap3")) ? 400.0f : 0.0f) &&
							!!Tactical.GroundArea == Owned.Contains(TEXT("Fire")) && !!Tactical.Submunition == Owned.Contains(TEXT("Split")));
					}
				}
				else
				{
					TestTrue(TEXT("Skill upgrades keep the original item"), Step.Item && Step.Item == Tree->FindNode(Path[0])->Item);
				}
			}
			TestEqual(TEXT("Slot budget"), Cost, Slot == S::Mobility ? 7 : Slot == S::Deployment ? 8 : 10);
			const FArenaTalentBuild Build = Tree->Resolve(Slot, Path, BaseKit);
			TestTrue(TEXT("Every path resolves an item"), !!Build.Item);
			for (const FArenaTalentNode& Node : Tree->Nodes)
			{
				if (Node.Slot == Slot && !Path.Contains(Node.Id))
				{
					FName Conflict;
					TestEqual(TEXT("No branch switching after purchase"), Tree->Evaluate(Node.Id, Path, 100, &Conflict), R::Excluded);
					TestTrue(TEXT("The lock explanation identifies an actual purchase"), Path.Contains(Conflict));
				}
			}
			if (Slot == S::Primary)
			{
				TestTrue(TEXT("Shared throw patterns"), Path.Last() == TEXT("Burst") ?
					Build.Grenade->BurstFireCount == 3 && Build.Grenade->ProjectileSpeed == 2000.0f && Build.Grenade->GrenadeAbilityCooldownTime == 3.0f :
					Build.Grenade->SpreadFireCount == 4 && Build.Grenade->ProjectileSpeed == 1500.0f && Build.Grenade->GrenadeAbilityCooldownTime == 2.5f);
			}
			else if (Slot == S::Secondary)
			{
				const FArenaTacticalGrenadeSettings& Tactical = Build.Grenade->Tactical;
				TestTrue(TEXT("Fire or contact submunitions"), Path.Last() == TEXT("Fire") ?
					Tactical.GroundArea && Tactical.GroundArea->Settings.Lifetime == 6.0f && Tactical.GroundArea->Settings.Radius == 300.0f :
					Tactical.Submunition && Tactical.Submunition->ImpactDetonationPolicy.HasTagExact(TAG_DetonationPolicy_OnImpact) &&
					Tactical.SubmunitionCount == 3);
			}
			else
			{
				TestTrue(TEXT("A skill upgrade adds a modifier or area"), !Build.Modifiers.IsEmpty() || Build.GroundArea);
				if (Slot == S::Deployment)
				{
					TestTrue(TEXT("Deployment can actually run"), Build.Deployment && Build.Deployment->SupportsDeploymentAbility());
				}
			}
		}
	}

	TestEqual(TEXT("All nodes reachable"), Reached.Num(), Tree->Nodes.Num());
	int32 Combinations = 0;
	for (const auto& Primary : Routes[0])
	{
		for (const auto& Secondary : Routes[1])
		{
			for (const auto& Mobility : Routes[2])
			{
				for (const auto& Deployment : Routes[3])
				{
					TArray<FName> Purchases = Primary;
					Purchases.Append(Secondary);
					Purchases.Append(Mobility);
					Purchases.Append(Deployment);
					TArray<FName> Owned;
					int32 Wallet = 35;
					for (FName Id : Purchases)
					{
						if (Tree->Evaluate(Id, Owned, Wallet) != R::Available)
						{
							AddError(FString::Printf(TEXT("Failed to spend shared wallet on %s"), *Id.ToString()));
							return false;
						}
						Wallet -= Tree->FindNode(Id)->Cost;
						Owned.Add(Id);
					}
					TestEqual(TEXT("Fully equipped wallet"), Wallet, 0);
					++Combinations;
				}
			}
		}
	}
	TestEqual(TEXT("Complete builds"), Combinations, 384);
	TestEqual(TEXT("Unknown requests rejected"), Tree->Evaluate(TEXT("NotANode"), {}, 100), R::Unknown);
	AddInfo(FString::Printf(TEXT("Verified %d complete builds including every shared final and %d paid nodes"), Combinations, Reached.Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionDataTest, "Arena.Progression.Content.DataOnlyVariants", ArenaProgressionTests::Flags)

bool FArenaProgressionDataTest::RunTest(const FString& Parameters)
{
	const UArenaProgressionDefinition* Tree = ArenaProgressionTests::LoadTree(*this);
	const FArenaStartingLoadout BaseKit = ArenaProgressionTests::GetStartingLoadout();
	if (!Tree)
	{
		return false;
	}

	using S = EArenaTalentSlot;
	using M = EArenaTalentModifier;
	auto* Variant = DuplicateObject<UArenaProgressionDefinition>(Tree, GetTransientPackage());
	const TArray<FName> Ricochet = {TEXT("Bounce1"), TEXT("Bounce2")};
	const TArray<FName> Return = {TEXT("Dash"), TEXT("Return")};
	for (FArenaTalentNode& Node : Variant->Nodes)
	{
		if (Node.Id == TEXT("Bounce2"))
		{
			Node.GrenadeOverride = DuplicateObject<UArenaGrenadeDefinitionData>(Node.GrenadeOverride.Get(), Variant);
			Node.GrenadeOverride->Shuriken.BounceLimit = 4;
		}
		if (Node.Id == TEXT("Return"))
		{
			Node.Modifiers.Add(M::ReturnWindowSeconds, 1.5f);
		}
	}
	TestTrue(TEXT("Pure configuration stays valid"), Variant->IsConfigured());
	TestEqual(TEXT("Configured reflection count"), Variant->Resolve(S::Primary, Ricochet, BaseKit).Grenade->Shuriken.BounceLimit, 4);
	TestEqual(TEXT("Configured return window"), Variant->Resolve(S::Mobility, Return, BaseKit).Value(M::ReturnWindowSeconds), 1.5f);
	TestEqual(TEXT("Shared grenade unchanged"), Tree->Resolve(S::Primary, Ricochet, BaseKit).Grenade->Shuriken.BounceLimit, 2);
	TestEqual(TEXT("Shared skill unchanged"), Tree->Resolve(S::Mobility, Return, BaseKit).Value(M::ReturnWindowSeconds), 1.0f);
	TestFalse(TEXT("Unowned modifiers are empty"), Variant->Resolve(S::Mobility, {TEXT("Dash")}, BaseKit).Has(M::ReturnWindowSeconds));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaInventoryGrantValidationTest, "Arena.Progression.Content.ItemGrantContract", ArenaProgressionTests::Flags)

bool FArenaInventoryGrantValidationTest::RunTest(const FString& Parameters)
{
	const UArenaProgressionDefinition* Tree = ArenaProgressionTests::LoadTree(*this);
	const FArenaTalentNode* Roll = Tree ? Tree->FindNode(TEXT("Roll")) : nullptr;
	const FArenaTalentNode* Shield = Tree ? Tree->FindNode(TEXT("Shield")) : nullptr;
	if (!TestTrue(TEXT("Both production skill types are available"), Roll && Roll->Item && Shield && Shield->Item))
	{
		return false;
	}

	FArenaItemGrant Grant;
	const FGameplayTag Mobility = TAG_LoadoutType_Ability_MovementAbility;
	const FGameplayTag Deployment = TAG_LoadoutType_Ability_DeploymentAbility;
	TestTrue(TEXT("The item contract resolves a real movement grant"), Grant.Resolve(Roll->Item, Mobility) && Grant.AbilitySet);
	TestFalse(TEXT("The requested slot must match the item"), Grant.Resolve(Roll->Item, Deployment));

	// Use private instances, never mutate shared item defaults or their referenced assets.
	auto* Item = NewObject<UArenaInventoryItemDefinition>(GetTransientPackage(), Roll->Item);
	const auto* Original = Cast<UInventoryFragment_AddAbilitySet>(Item->FindFragmentByClass(UInventoryFragment_AddAbilitySet::StaticClass()));
	const auto* Effects = FindFProperty<FArrayProperty>(UArenaAbilitySet::StaticClass(), TEXT("GrantedGameplayEffects"));
	const auto* SetProperty = FindFProperty<FObjectProperty>(UInventoryFragment_AddAbilitySet::StaticClass(), TEXT("AbilitySetToApply"));
	if (!TestTrue(TEXT("The movement grant can be copied"), Original && Original->GetAbilitySetToApply() && Effects && SetProperty))
	{
		return false;
	}

	auto* Set = DuplicateObject<UArenaAbilitySet>(Original->GetAbilitySetToApply(), Item);
	auto* EffectList = Effects->ContainerPtrToValuePtr<TArray<FArenaAbilitySet_GameplayEffect>>(Set);
	EffectList->AddDefaulted_GetRef().GameplayEffect = UGameplayEffect::StaticClass();
	TestNull(TEXT("A matching ability cannot hide a gameplay effect"), UInventoryFragment_LoadoutItemData::GetSlotAbility(Mobility, Set));

	auto* Extra = NewObject<UInventoryFragment_AddAbilitySet>(Item);
	SetProperty->SetObjectPropertyValue_InContainer(Extra, Set);
	Item->Fragments.Add(Extra);
	TestFalse(TEXT("A second grant containing an effect is rejected before creation"), Grant.Resolve(*Item, Mobility));
	Item->Fragments.RemoveAt(Item->Fragments.Num() - 1);
	TestTrue(TEXT("The original fragment still resolves"), Grant.Resolve(*Item, Mobility));
	Item->Fragments.Add(NewObject<UInventoryFragment_DeployDef>(Item));
	TestFalse(TEXT("Movement items reject deployment fragments"), Grant.Resolve(*Item, Mobility));
	Item->Fragments.Reset();
	TestTrue(TEXT("Non-combat items do not require a slot or ability"), Grant.Resolve(*Item) && !Grant.RequiresPawn());

	auto* DeployItem = NewObject<UArenaInventoryItemDefinition>(GetTransientPackage(), Shield->Item);
	const auto* DataProperty = FindFProperty<FObjectProperty>(UInventoryFragment_DeployDef::StaticClass(), TEXT("DeployDefinitionData"));
	if (!TestTrue(TEXT("Deployment data is required"), DataProperty && Grant.Resolve(*DeployItem, Deployment) && Grant.Deployment))
	{
		return false;
	}
	for (TObjectPtr<UArenaInventoryItemFragment>& Fragment : DeployItem->Fragments)
	{
		if (Fragment->IsA<UInventoryFragment_DeployDef>())
		{
			auto* BrokenDeploy = NewObject<UInventoryFragment_DeployDef>(DeployItem);
			DataProperty->SetObjectPropertyValue_InContainer(BrokenDeploy, NewObject<UArenaDeploymentDefinitionData>(DeployItem));
			Fragment = BrokenDeploy;
		}
	}
	TestFalse(TEXT("Unsupported deployment behavior cannot be granted"), Grant.Resolve(*DeployItem, Deployment));

	const FArenaStartingLoadout Kit = ArenaProgressionTests::GetStartingLoadout();
	if (!TestTrue(TEXT("The base grenade has a valid projectile"), Grant.Resolve(Kit.SecondaryItem) && Grant.Grenade))
	{
		return false;
	}
	auto* Invalid = DuplicateObject<UArenaGrenadeDefinitionData>(Grant.Grenade, Item);
	Invalid->Tactical.bRemoteDetonation = true;
	Invalid->Tactical.bSuspend = false;
	TestFalse(TEXT("Remote detonation requires suspension at runtime"), Invalid->CanReplace(Grant.Grenade));
	Invalid->Tactical = Grant.Grenade->Tactical;
	Invalid->GrenadeClass = nullptr;
	TestFalse(TEXT("A missing projectile class cannot spawn"), Invalid->HasSpawnableClass());
	TestNull(TEXT("Invalid classes fail before world access"), UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(
		nullptr, FTransform::Identity, Invalid, nullptr, nullptr));
	Invalid->GrenadeClass = Grant.Grenade->GrenadeClass;
	Invalid->GrenadeSlotCooldownTag = FGameplayTag();
	TestTrue(TEXT("A standalone projectile does not need a player slot"), Invalid->HasSpawnableClass() && !Invalid->CanReplace(Grant.Grenade));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionValidationTest, "Arena.Progression.Content.RejectBrokenGraphs", ArenaProgressionTests::Flags)

bool FArenaProgressionValidationTest::RunTest(const FString& Parameters)
{
	const UArenaProgressionDefinition* Tree = ArenaProgressionTests::LoadTree(*this);
	const FArenaStartingLoadout BaseKit = ArenaProgressionTests::GetStartingLoadout();
	if (!Tree)
	{
		return false;
	}
	auto* Copy = DuplicateObject<UArenaProgressionDefinition>(Tree, GetTransientPackage());
	auto Edit = [Copy, Tree](FName Id) -> FArenaTalentNode&
	{
		Copy->Nodes = Tree->Nodes;
		return *Copy->Nodes.FindByPredicate([Id](const FArenaTalentNode& Node)
		{
			return Node.Id == Id;
		});
	};
	FArenaTalentNode& Untranslated = Edit(TEXT("Bounce1"));
	Untranslated.Title = FText::GetEmpty();
	Untranslated.Description = FText::GetEmpty();
	TestTrue(TEXT("Missing display text cannot disable purchases"), Copy->IsConfigured() &&
		Copy->Evaluate(Untranslated.Id, {}, Untranslated.Cost) == EArenaPurchaseResult::Available &&
		Copy->Resolve(Untranslated.Slot, {Untranslated.Id}, BaseKit).Grenade == Untranslated.GrenadeOverride);
	FDataValidationContext TextContext;
	TestTrue(TEXT("The editor still reports missing display text"),
		Copy->IsDataValid(TextContext) == EDataValidationResult::Invalid && TextContext.GetNumErrors() > 0);

	Edit(TEXT("Bounce1")).RequiresAny = {TEXT("Bounce2")};
	TestFalse(TEXT("Cyclic dependency rejected"), Copy->IsConfigured());
	Edit(TEXT("Recall3")).Cost = 0;
	TestFalse(TEXT("No free upgrades"), Copy->IsConfigured());
	Edit(TEXT("Air2")).RequiresAny.Add(TEXT("Bounce1"));
	TestFalse(TEXT("No cross-slot prerequisites"), Copy->IsConfigured());
	Edit(TEXT("Trap2")).Id = TEXT("Air3");
	TestFalse(TEXT("Duplicated ID rejected"), Copy->IsConfigured());
	using S = EArenaTalentSlot;
	const UArenaAbilitySet* LegacyRoll = LoadObject<UArenaAbilitySet>(nullptr,
		TEXT("/Game/Blueprints/AbilitySystem/Data/AbilityData/DA_Ability_DodgeRoll.DA_Ability_DodgeRoll"));
	TestTrue(TEXT("The legacy roll is a same-input counterexample"), LegacyRoll && LegacyRoll->GetAbilityGrants().Num() == 1 &&
		LegacyRoll->GetAbilityGrants()[0].InputTag.GetTagName() == TEXT("InputTag.Mobility"));
	TestNull(TEXT("The legacy roll is rejected despite matching input"), UInventoryFragment_LoadoutItemData::GetSlotAbility(TAG_LoadoutType_Ability_MovementAbility, LegacyRoll));
	Edit(TEXT("Drone")).Item = Tree->FindNode(TEXT("Roll"))->Item;
	TestFalse(TEXT("Q must not grant a Shift ability"), Copy->IsConfigured());
	Edit(TEXT("Kick")).Item = Tree->FindNode(TEXT("Roll"))->Item;
	TestFalse(TEXT("Upgrading cannot re-grant the item"), Copy->IsConfigured());
	Edit(TEXT("Dash")).GroundArea = Tree->FindNode(TEXT("SpiderFire"))->GroundArea;
	TestFalse(TEXT("Movement cannot own deployment areas"), Copy->IsConfigured());
	Edit(TEXT("Air2")).Modifiers.Add(EArenaTalentModifier::RefreshPrimary, 1.0f);
	TestFalse(TEXT("Grenade nodes cannot supply skill modifiers"), Copy->IsConfigured());

	const TArray<FName> Burst = {TEXT("Bounce1"), TEXT("Bounce2"), TEXT("Bounce3"), TEXT("Burst")};
	TestNull(TEXT("A shared finisher requires a purchased route"), Tree->Resolve(S::Primary, {TEXT("Burst")}, BaseKit).Grenade);
	TestNull(TEXT("A finisher cannot use two parents"),
		Tree->Resolve(S::Primary, {TEXT("Bounce1"), TEXT("Bounce2"), TEXT("Bounce3"), TEXT("Recall3"), TEXT("Burst")}, BaseKit).Grenade);
	Edit(TEXT("Burst")).GrenadeVariants.Remove(TEXT("Bounce3"));
	TestFalse(TEXT("Every route requires its own variant"), Copy->IsConfigured());
	TestNull(TEXT("Missing variant never falls back to the previous rank"), Copy->Resolve(S::Primary, Burst, BaseKit).Grenade);
	Edit(TEXT("Burst")).GrenadeVariants.Add(TEXT("Bounce3"), Tree->FindNode(TEXT("Air2"))->GrenadeOverride);
	TestFalse(TEXT("A variant must keep its grenade slot"), Copy->IsConfigured());
	TestNull(TEXT("Wrong-slot variant cannot equip"), Copy->Resolve(S::Primary, Burst, BaseKit).Grenade);
	Edit(TEXT("Burst")).GrenadeOverride = Tree->FindNode(TEXT("Bounce3"))->GrenadeOverride;
	TestFalse(TEXT("A shared finisher has no fallback override"), Copy->IsConfigured());
	TestNull(TEXT("Conflicting definition sources cannot equip"), Copy->Resolve(S::Primary, Burst, BaseKit).Grenade);
	Edit(TEXT("Burst")).GrenadeVariants.Add(TEXT("Recall3"), Tree->FindNode(TEXT("Burst"))->GrenadeVariants.FindRef(TEXT("Bounce3")));
	TestFalse(TEXT("Shared branches cannot alias the same projectile"), Copy->IsConfigured());

	FArenaTalentNode& Split = Edit(TEXT("Split"));
	auto& AirSplit = Split.GrenadeVariants.FindChecked(TEXT("Air3"));
	AirSplit = DuplicateObject<UArenaGrenadeDefinitionData>(AirSplit.Get(), Copy);
	AirSplit->Tactical.Submunition = AirSplit;
	TestFalse(TEXT("Submunitions cannot recursively split"), Copy->IsConfigured());
	TestNull(TEXT("Recursive definition cannot equip"),
		Copy->Resolve(S::Secondary, {TEXT("Air1"), TEXT("Air2"), TEXT("Air3"), TEXT("Split")}, BaseKit).Grenade);
	return true;
}
#endif
