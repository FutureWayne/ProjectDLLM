// Copyright Ludens Studio. All Rights Reserved.

#include "Tests/ArenaProgressionTestTypes.h"

#include "Components/BoxComponent.h"
#include "GameplayEffect.h"

UArenaProgressionTestDelayedPassive::UArenaProgressionTestDelayedPassive()
{
	ActivationPolicy = EArenaAbilityActivationPolicy::OnSpawn;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
}

bool UArenaProgressionTestDelayedPassive::ShouldReplicateAbilitySpec(const FGameplayAbilitySpec& AbilitySpec) const
{
	return AbilitySpec.Level >= 2 && Super::ShouldReplicateAbilitySpec(AbilitySpec);
}

void UArenaProgressionTestDelayedPassive::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	++StartCount;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}

void UArenaProgressionTestDelayedPassive::Finish()
{
	K2_EndAbility();
}

AArenaProgressionTestChamber::AArenaProgressionTestChamber()
{
	UBoxComponent* Volume = CreateDefaultSubobject<UBoxComponent>(TEXT("Chamber"));
	SetRootComponent(Volume);
	Volume->InitBoxExtent(FVector(100, 220, 250));
	Volume->SetCollisionResponseToAllChannels(ECR_Ignore);
	Volume->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	Volume->SetGenerateOverlapEvents(true);
	Volume->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InfiniteEffectApplicationPolicy = EEffectApplicationPolicy::ApplyOnOverlap;
	InfiniteEffectRemovalPolicy = EEffectRemovalPolicy::RemoveOnEndOverlap;
}

void AArenaProgressionTestChamber::SetChamberEffect(TSubclassOf<UGameplayEffect> Effect)
{
	InfiniteGameplayEffectClass = Effect;
}

void AArenaProgressionTestChamber::ApplyToOccupant(AActor* Occupant)
{
	if (IsOverlappingActor(Occupant))
	{
		OnOverlap(Occupant);
	}
}

void AArenaProgressionTestChamber::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);
	ApplyToOccupant(OtherActor);
}

void AArenaProgressionTestChamber::NotifyActorEndOverlap(AActor* OtherActor)
{
	Super::NotifyActorEndOverlap(OtherActor);
	OnEndOverlap(OtherActor);
}

UArenaProgressionTestWarmup::UArenaProgressionTestWarmup()
{
	GamePhaseTag = FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Warmup"));
}

UArenaProgressionTestPlaying::UArenaProgressionTestPlaying()
{
	GamePhaseTag = FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"));
}

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Ability/ArenaGameplayAbility_Dash.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_FromSkillItem.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.h"
#include "AbilitySystem/ArenaAbilitySet.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/ArenaGameplayAbility.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Actor/ArenaGroundAreaEffect.h"
#include "Actor/ArenaWeaponSpawner.h"
#include "AIController.h"
#include "ArenaGameplayTags.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Character/ArenaHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Equipment/ArenaEquipmentDefinition.h"
#include "Equipment/ArenaEquipmentInstance.h"
#include "Equipment/ArenaEquipmentManagerComponent.h"
#include "Equipment/ArenaPickupDefinition.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Inventory/ArenaShurikenItemInstance.h"
#include "GameMode/TeamsGameMode.h"
#include "GameState/ArenaGameState.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Inventory/ArenaItemGrant.h"
#include "Inventory/ArenaSkillSettings.h"
#include "Inventory/InventoryFragment_EquippableItem.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Messages/ArenaEliminationMessage.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "Player/ArenaPlayerController.h"
#include "Player/ArenaPlayerState.h"
#include "Player/ArenaProgressionComponent.h"
#include "Player/TDM_PlayerSpawningManagerComponent.h"
#include "System/ArenaSystemStatics.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/ArenaReturningShurikenTestTypes.h"
#include "UObject/Script.h"
#include "Weapon/ArenaDeploymentBehaviorComponent.h"
#include "Weapon/ArenaDeploymentDefinitionData.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Weapon/ArenaReturningShuriken.h"
#include "Weapon/ArenaTacticalGrenade.h"

namespace ArenaProgressionCombat
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	using S = EArenaTalentSlot;
	using M = EArenaTalentModifier;

	enum class ESceneSetup
	{
		Match,
		Warmup,
		NoSpawningRule,
		NoProgression
	};

	/** Each scenario uses an isolated server, real fragments, ASC grants, room overlaps and the production purchase route.
	 * A private copy of the tree pays the whole budget for one death to keep these physics tests independent of match length. */
	struct FMatchScene
	{
		UGameInstance* Instance = nullptr;
		UWorld* World = nullptr;
		ATeamsGameMode* Mode = nullptr;
		UArenaProgressionDefinition* Tree = nullptr;
		AArenaProgressionTestChamber* Chamber = nullptr;
		AArenaPlayerController* PC = nullptr;
		AArenaPlayerController* Opponent = nullptr;
		AArenaCharacter* Player = nullptr;
		AArenaCharacter* Enemy = nullptr;
		UArenaProgressionComponent* Shop = nullptr;
		UArenaAbilitySystemComponent* ASC = nullptr;
		UClass* ControllerClass = nullptr;
		const FVector Home = FVector(-1500, 0, 98);

		~FMatchScene()
		{
			if (World)
			{
				World->BeginTearingDown();
				World->EndPlay(EEndPlayReason::Quit);
				Instance->Shutdown();
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
			}
		}

		bool Start(FAutomationTestBase& Test, ESceneSetup Setup = ESceneSetup::Match)
		{
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->InitializeStandalone();
			World = Instance->GetWorld();
			World->GetWorldSettings()->DefaultGameMode = ATeamsGameMode::StaticClass();
			World->SetGameMode(FURL());
			World->InitializeActorsForPlay(FURL());
			Mode = World->GetAuthGameMode<ATeamsGameMode>();
			AArenaGameState* Game = World->GetGameState<AArenaGameState>();
			if (!Test.TestTrue(TEXT("TDM fixture has a real game mode and game state"), Mode && Game))
			{
				return false;
			}

			ControllerClass = LoadClass<AArenaPlayerController>(nullptr, TEXT("/Game/Blueprints/PlayerController/B_ArenaPlayerController.B_ArenaPlayerController_C"));
			if (!Test.TestNotNull(TEXT("Production player controller"), ControllerClass))
			{
				return false;
			}

			const bool bCheckWarmup = Setup == ESceneSetup::Warmup;
			const bool bWithSpawningRule = Setup == ESceneSetup::Match || bCheckWarmup;
			if (Setup != ESceneSetup::NoProgression)
			{
				UClass* Production = LoadClass<AArenaPlayerState>(nullptr, TEXT("/Game/Blueprints/Game/PlayerState/B_ArenaPlayerState.B_ArenaPlayerState_C"));
				const auto* Defaults = Production ? GetDefault<AArenaPlayerState>(Production)->GetProgression() : nullptr;
				if (!Test.TestTrue(TEXT("Match content exists"), Defaults && Defaults->GetDefinition()))
				{
					return false;
				}
				Tree = DuplicateObject<UArenaProgressionDefinition>(Defaults->GetDefinition(), Mode);
				Tree->DeathAward = 35;
			}
			if (bWithSpawningRule)
			{
				auto* Rule = NewObject<UTDM_PlayerSpawningManagerComponent>(Game);
				Rule->RegisterComponent();
			}
			World->BeginPlay();
			World->GetWorldSettings()->NotifyBeginPlay();
			Box(FVector(0, 0, -50), FVector(10000, 10000, 50));
			if (Tree)
			{
				UClass* ChamberEffect = LoadClass<UGameplayEffect>(nullptr,
					TEXT("/Game/Blueprints/AbilitySystem/GameplayEffects/GE_RespawnChamber.GE_RespawnChamber_C"));
				Chamber = World->SpawnActor<AArenaProgressionTestChamber>(Home, FRotator::ZeroRotator);
				if (!Test.TestTrue(TEXT("Chamber and production effect exist"), Chamber && ChamberEffect))
				{
					return false;
				}
				Chamber->SetChamberEffect(ChamberEffect);
			}

			PC = SpawnController(1);
			Opponent = SpawnController(2);
			if (!Test.TestTrue(TEXT("Both players have real player states"), PC && Opponent))
			{
				return false;
			}
			Player = SpawnPlayer(PC, Home);
			Enemy = SpawnPlayer(Opponent, FVector(4800, 2000, 98));
			ASC = PC->GetArenaAbilitySystemComponent();
			Shop = PC->GetArenaPlayerState()->GetProgression();
			Tick(3);
			auto* Phases = World->GetSubsystem<UArenaGamePhaseSubsystem>();
			if (Setup == ESceneSetup::NoProgression)
			{
				Phases->StartPhase(UArenaProgressionTestPlaying::StaticClass());
				return Test.TestTrue(TEXT("Both players start combat with no progression component"),
					Player && Enemy && ASC && !Shop && !PC->GetArenaPlayerState()->FindComponentByClass<UArenaProgressionComponent>() &&
					!Opponent->GetArenaPlayerState()->FindComponentByClass<UArenaProgressionComponent>());
			}
			if (!Test.TestTrue(TEXT("First spawn receives both room tags"), Player && Enemy && ASC && Shop &&
				ASC->GetTagCount(ArenaGameplayTags::Gameplay_Progression_CanShop) == 1 &&
				ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity)))
			{
				return false;
			}
			if (bCheckWarmup)
			{
				Phases->StartPhase(UArenaProgressionTestWarmup::StaticClass());
				Test.TestTrue(TEXT("Warmup active"), Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Warmup"))));
				Test.TestFalse(TEXT("The server rejects shopping during warmup despite the chamber GE"), Shop->CanShop());
			}
			else
			{
				Phases->StartPhase(UArenaProgressionTestPlaying::StaticClass());
			}
			if (!bWithSpawningRule)
			{
				return Test.TestTrue(TEXT("Player defaults and the GE work independently of the TDM spawning rule"),
					Shop->GetDefinition() == Tree && Shop->CanShop());
			}
			if (!Test.TestTrue(TEXT("Starts with the two production grenades only"),
				Shop->GetDefinition() == Tree && Shop->GetSnapshot().Balance == 0 &&
				PC->FindComponentByClass<UArenaInventoryManagerComponent>()->GetAllItems().Num() == 2))
			{
				return false;
			}

			if (!bCheckWarmup)
			{
				Test.TestTrue(TEXT("First spawn can open the tree without any deaths or points"), Shop->CanOpenTalentTree());
			}

			LeaveChamber();
			Test.TestFalse(TEXT("Exiting prevents shopping immediately"), Shop->CanShop());
			Test.TestFalse(TEXT("Exiting removes the room tag even on the first life"),
				ASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanShop));
			Test.TestFalse(TEXT("Exiting removes room protection"), ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
			UAbilitySystemComponent* Source = Enemy->GetAbilitySystemComponent();
			const UGameplayEffect* Damage = GetDefault<UGameplayEffect>(UArenaHealthComponent::FindHealthComponent(Player)->SelfDestructEffect);
			FGameplayEffectSpec Spec(Damage, Source->MakeEffectContext(), 1.0f);
			if (bCheckWarmup)
			{
				Source->ApplyGameplayEffectSpecToTarget(Spec, ASC);
				Test.TestTrue(TEXT("Lethal warmup hit gives neither player a reward"),
					UArenaHealthComponent::FindHealthComponent(Player)->GetHealth() <= 0.0f && Shop->GetSnapshot().Balance == 0 &&
					Opponent->GetArenaPlayerState()->GetProgression()->GetSnapshot().Balance == 0);
				PC->UnPossess();
				Player->Destroy();
				Tick(2);
				Phases->StartPhase(UArenaProgressionTestPlaying::StaticClass());
				Player = SpawnPlayer(PC, Home);
				Tick(3);
				Test.TestTrue(TEXT("The first playing pawn can shop with an empty wallet"), Shop->CanShop() && Shop->GetSnapshot().Balance == 0);
				LeaveChamber();
			}
			Source->ApplyGameplayEffectSpecToTarget(Spec, ASC);
			if (!Test.TestEqual(TEXT("Isolated fixture award"), Shop->GetSnapshot().Balance, 35))
			{
				return false;
			}

			PC->UnPossess();
			Player->Destroy();
			Tick(2);
			Player = SpawnPlayer(PC, Home);
			Tick(3);
			return Test.TestTrue(TEXT("The respawned player receives one shopping tag"),
				ASC->GetTagCount(ArenaGameplayTags::Gameplay_Progression_CanShop) == 1 && Shop->CanShop());
		}

		void LeaveChamber()
		{
			Player->SetActorLocation(Home + FVector(0, 500, 0));
		}

		FActiveGameplayEffectHandle ApplyTrainingEffect()
		{
			const UClass* Training = LoadClass<UGameplayEffect>(nullptr,
				TEXT("/Game/Blueprints/AbilitySystem/GameplayEffects/GE_CombatGymCanShop.GE_CombatGymCanShop_C"));
			return Training ? ASC->ApplyGameplayEffectToSelf(GetDefault<UGameplayEffect>(Training), 1.0f, ASC->MakeEffectContext()) :
				FActiveGameplayEffectHandle();
		}

		AArenaPlayerController* SpawnController(int32 Team)
		{
			auto* Controller = World->SpawnActor<AArenaPlayerController>(ControllerClass);
			if (Controller && Controller->GetPlayerState<AArenaPlayerState>())
			{
				// Standalone physics worlds have neither a net driver nor a viewport-backed ULocalPlayer.
				Controller->SetAsLocalPlayerController();
				UArenaProgressionComponent* Progression = Controller->GetArenaPlayerState()->GetProgression();
				if (Tree)
				{
					if (!Progression)
					{
						return nullptr;
					}
					Progression->ProgressionDefinition = Tree;
				}
				else if (Progression)
				{
					Progression->DestroyComponent();
				}
				CastChecked<IGenericTeamAgentInterface>(Controller->PlayerState)->SetGenericTeamId(IntegerToGenericTeamId(Team));
				return Controller;
			}
			return nullptr;
		}

		AArenaCharacter* SpawnPlayer(AArenaPlayerController* Controller, FVector Location)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* Pawn = World->SpawnActor<AArenaShurikenTestCharacter>(Location, FRotator::ZeroRotator, Params);
			// The production equipment attaches the held cosmetics to the toss sockets.
			Pawn->GetMesh()->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr,
				TEXT("/Game/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin")));
			Pawn->GetCharacterMovement()->GravityScale = 1.0f;
			Pawn->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
			UArenaHealthComponent::FindHealthComponent(Pawn)->SelfDestructEffect = LoadClass<UGameplayEffect>(nullptr,
				TEXT("/Game/Blueprints/AbilitySystem/GameplayEffects/GE_DamageInstantKill.GE_DamageInstantKill_C"));
			Controller->Possess(Pawn);
			// The test pawn gains its PlayerState ASC after its initial overlap, like the production character.
			if (Chamber)
			{
				Chamber->ApplyToOccupant(Pawn);
			}
			return Pawn;
		}

		bool Buy(FAutomationTestBase& Test, TArray<FName> Names)
		{
			for (FName Name : Names)
			{
				const auto* Node = Tree->FindNode(Name);
				const bool bUpgrade = Node && !Node->Item;
				const auto* Previous = bUpgrade ? PC->FindComponentByClass<UArenaInventoryManagerComponent>()->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(Node->Slot)) : nullptr;
				TArray<FGameplayAbilitySpecHandle> Existing;
				for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
				{
					Existing.Add(Spec.Handle);
				}
				Shop->RequestPurchase(Name);
				if (!Test.TestTrue(FString::Printf(TEXT("Granted purchased node %s"), *Name.ToString()), Shop->GetSnapshot().Owned.Contains(Name)))
				{
					return false;
				}
				const auto* Current = PC->FindComponentByClass<UArenaInventoryManagerComponent>()->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(Node->Slot));
				Test.TestNotNull(TEXT("The input, source instance and granted class agree"), Current);
				if (bUpgrade)
				{
					Test.TestTrue(TEXT("Upgrade preserves the item and every existing spec"), Current == Previous &&
						Existing.Num() == ASC->GetActivatableAbilities().Num() &&
						!Existing.ContainsByPredicate([this](FGameplayAbilitySpecHandle Handle) { return !ASC->FindAbilitySpecFromHandle(Handle); }));
				}
			}
			return true;
		}

		void Tick(int32 Frames)
		{
			for (int32 Index = 0; Index < Frames; ++Index)
			{
				++GFrameCounter;
				World->Tick(LEVELTICK_All, 0.02f);
			}
		}

		void Box(FVector Center, FVector Extent)
		{
			AActor* Actor = World->SpawnActor<AActor>();
			UBoxComponent* Shape = NewObject<UBoxComponent>(Actor);
			Actor->SetRootComponent(Shape);
			Shape->SetBoxExtent(Extent);
			Shape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Shape->SetCollisionObjectType(ECC_WorldStatic);
			Shape->SetCollisionResponseToAllChannels(ECR_Block);
			Actor->SetActorLocation(Center);
			Shape->SetMobility(EComponentMobility::Static);
			Shape->RegisterComponent();
		}

		AArenaGrenadeBase* Throw(S Slot, FVector Origin, FRotator Aim = FRotator::ZeroRotator)
		{
			auto* Shot = UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(World, FTransform(Aim, Origin),
				Shop->Resolve(Slot).Grenade, PC->PlayerState, Player);
			if (auto* Blade = Cast<AArenaReturningShuriken>(Shot); Blade && Blade->CanRecall())
			{
				UArenaShurikenItemInstance::Find(Player)->TrackShuriken(Blade);
			}
			else if (auto* Tactical = Cast<AArenaTacticalGrenade>(Shot))
			{
				UArenaTacticalGrenadeItemInstance::Find(Player)->TrackGrenade(Tactical);
			}
			return Shot;
		}

		UArenaDeploymentBehaviorComponent* Deploy(FAutomationTestBase& Test)
		{
			Input(TEXT("InputTag.Deploy"));
			Tick(2);
			Input(TEXT("InputTag.Deploy"));
			Tick(2);
			Test.TestTrue(TEXT("Q committed its cooldown"), ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Deploy"))));
			UArenaDeploymentBehaviorComponent* Result = nullptr;
			int32 Count = 0;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (UArenaDeploymentBehaviorComponent* Behavior = It->FindComponentByClass<UArenaDeploymentBehaviorComponent>())
				{
					Result = Behavior;
					++Count;
				}
			}
			Test.TestEqual(TEXT("Repeated Q deploys exactly one actor"), Count, 1);
			return Result;
		}

		void Input(FName Name)
		{
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Name);
			PC->Input_AbilityInputTagPressed(Tag);
			ASC->ProcessAbilityInput(0.02f, false);
			PC->Input_AbilityInputTagReleased(Tag);
			ASC->ProcessAbilityInput(0.02f, false);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionBladeTest, "Arena.Progression.Combat.BladeVolleyAndBonus", ArenaProgressionCombat::Flags)

bool FArenaProgressionBladeTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	auto* Primary = UArenaShurikenItemInstance::Find(Scene.Player);
	if (!TestNotNull(TEXT("The primary is a shuriken inventory instance"), Primary))
	{
		return false;
	}
	Scene.Box(FVector(900, 0, 250), FVector(10, 900, 250));
	AArenaGrenadeBase* StartingBlade = Scene.Throw(S::Primary, FVector(0, 0, 115));
	Scene.Tick(10);
	TestFalse(TEXT("Initial blade explodes on first contact"), IsValid(StartingBlade));
	TestNull(TEXT("Free blade never consumes recall input"), Primary->GetActiveShuriken());
	if (!Scene.Buy(*this, {TEXT("Recall1"), TEXT("Recall2"), TEXT("Recall3"), TEXT("Fan")}))
	{
		return false;
	}
	Scene.Player->SetActorLocation(FVector(0, 0, 98));
	Scene.Enemy->SetActorLocation(FVector(430, 0, 98));
	Primary->BeginBladeVolley();
	for (int32 Index = 0; Index < 4; ++Index)
	{
		Scene.Throw(S::Primary, FVector(95, 0, 115), FRotator(0, (Index - 1) * 10, 0));
	}
	Scene.Tick(37);
	TestEqual(TEXT("Mature outbound blade pierces and kills"), UArenaHealthComponent::FindHealthComponent(Scene.Enemy)->GetHealth(), 0.0f);
	TestNotNull(TEXT("Lodged volley awaits input"), Primary->GetActiveShuriken());
	Scene.Input(TEXT("InputTag.Grenade.Primary"));
	Scene.Player->SetActorLocation(FVector(0, 200, 98));
	Scene.Tick(20);
	TestNull(TEXT("All four blades tracked the moving caster"), Primary->GetActiveShuriken());
	TestTrue(TEXT("First catch grants one free throw"), Primary->GetCommand().Action == EArenaBladeAction::Bonus);
	Scene.PC->SetControlRotation(FRotator::ZeroRotator);
	Scene.Box(Scene.Player->GetPawnViewLocation() + FVector(40, 0, 0), FVector(1, 100, 50));
	Scene.Input(TEXT("InputTag.Grenade.Primary"));
	TestFalse(TEXT("No extra bonus per blade"), Primary->GetCommand().Action == EArenaBladeAction::Bonus);
	TestNull(TEXT("Bonus is non-returning"), Primary->GetActiveShuriken());
	int32 BonusCount = 0;
	for (TActorIterator<AArenaGrenadeBase> It(Scene.World); It; ++It)
	{
		if (It->GetGrenadeDefinitionData() == Scene.Shop->Resolve(S::Primary, {}).Grenade)
		{
			++BonusCount;
		}
	}
	TestEqual(TEXT("Exactly one bonus projectile"), BonusCount, 1);
	Scene.Tick(1);
	TestFalse(TEXT("Bonus cannot spawn through thin cover at arm's length"), bool(TActorIterator<AArenaReturningShuriken>(Scene.World)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionBounceTest, "Arena.Progression.Combat.BounceAndDataOverride", ArenaProgressionCombat::Flags)

bool FArenaProgressionBounceTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	Scene.Box(FVector(320, 0, 250), FVector(10, 900, 250));
	Scene.Box(FVector(-320, 0, 250), FVector(10, 900, 250));
	auto VerifyFlight = [&](int32 Bounces)
	{
		AArenaReturningShuriken* Blade = Cast<AArenaReturningShuriken>(Scene.Throw(S::Primary, FVector(0, 0, 115)));
		if (!TestNotNull(TEXT("Configured blade class"), Blade))
		{
			return;
		}
		TestEqual(TEXT("Configured bounce budget"), Blade->GetRemainingBounces(), Bounces);
		Scene.Tick(4);
		for (int32 Left = Bounces - 1; Left >= 0; --Left)
		{
			TestTrue(TEXT("Each reflection consumes one bounce"), IsValid(Blade) && Blade->GetRemainingBounces() == Left);
			Scene.Tick(6);
		}
		TestFalse(TEXT("The next wall detonates it"), IsValid(Blade));
	};
	if (!Scene.Buy(*this, {TEXT("Bounce1")}))
	{
		return false;
	}
	VerifyFlight(1);
	FArenaTalentNode* Rank = Scene.Tree->Nodes.FindByPredicate([](const FArenaTalentNode& Node) { return Node.Id == TEXT("Bounce2"); });
	Rank->GrenadeOverride = DuplicateObject<UArenaGrenadeDefinitionData>(Rank->GrenadeOverride, Scene.Tree);
	if (!Scene.Buy(*this, {TEXT("Bounce2")}))
	{
		return false;
	}
	VerifyFlight(2);
	// Change the private asset copy only. Neither the projectile nor the purchased IDs change.
	Rank->GrenadeOverride->Shuriken.BounceLimit = 4;
	VerifyFlight(4);
	if (!Scene.Buy(*this, {TEXT("Bounce3")}))
	{
		return false;
	}
	Scene.Enemy->SetActorLocation(FVector(150, 0, 98));
	VerifyFlight(3);
	TestEqual(TEXT("Third rank pierces the first opponent"), UArenaHealthComponent::FindHealthComponent(Scene.Enemy)->GetHealth(), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionAirTest, "Arena.Progression.Combat.AirActionsAndFuse", ArenaProgressionCombat::Flags)

bool FArenaProgressionAirTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Air1")}))
	{
		return false;
	}

	const FVector Origin(0, 0, 580);
	auto* Grenade = Cast<AArenaTacticalGrenade>(Scene.Throw(S::Secondary, Origin));
	if (!TestNotNull(TEXT("Tactical projectile"), Grenade))
	{
		return false;
	}
	Grenade->SetGrenadeExplosionTimer(0.32f);
	Scene.Tick(7);
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	const FVector Stop = Grenade->GetActorLocation();
	Scene.Tick(4);
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	TestTrue(TEXT("Rank one holds position without remote detonation"), IsValid(Grenade) && Grenade->IsSuspended() &&
		Stop.Equals(Grenade->GetActorLocation(), 1.0f));
	Scene.Tick(6);
	TestFalse(TEXT("Suspension does not extend the cooked fuse"), IsValid(Grenade));

	FArenaTalentNode* Split = Scene.Tree->Nodes.FindByPredicate([](const FArenaTalentNode& Node) { return Node.Id == TEXT("Split"); });
	auto& Mother = Split->GrenadeVariants.FindChecked(TEXT("Air3"));
	Mother = DuplicateObject<UArenaGrenadeDefinitionData>(Mother, Scene.Tree);
	if (!Scene.Buy(*this, {TEXT("Air2"), TEXT("Air3"), TEXT("Split")}))
	{
		return false;
	}
	Scene.Enemy->SetActorLocation(FVector(260, 0, 98));
	Grenade = CastChecked<AArenaTacticalGrenade>(Scene.Throw(S::Secondary, Origin));
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	Scene.Tick(22);
	TestTrue(TEXT("No early pull"), Scene.Enemy->GetActorLocation().X > 250.0);
	Scene.Tick(8);
	TestTrue(TEXT("Enemy is pulled toward the projected point after half a second"), Scene.Enemy->GetActorLocation().X < 240.0);

	// Editing the private definition after launch must affect only the next grenade.
	const auto* Child = Mother->Tactical.Submunition.Get();
	Mother->Tactical.SubmunitionCount = 0;
	Mother->Tactical.Submunition = nullptr;
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	TestFalse(TEXT("Third press detonates immediately"), IsValid(Grenade));
	int32 Shards = 0;
	for (TActorIterator<AArenaGrenadeBase> It(Scene.World); It; ++It)
	{
		if (It->GetGrenadeDefinitionData() == Child)
		{
			++Shards;
			TestTrue(TEXT("Airburst shards travel down"), It->GetActorForwardVector().Z < -0.5f);
			TestTrue(TEXT("Child keeps its parent attribution"), It->GetSourceGrenadeDefinition() == Mother.Get());
		}
	}
	TestEqual(TEXT("The in-flight grenade retains three shards"), Shards, 3);
	Scene.Tick(60);
	TestFalse(TEXT("Shards detonate on floor contact and do not recursively split"), bool(TActorIterator<AArenaGrenadeBase>(Scene.World)));
	Grenade = CastChecked<AArenaTacticalGrenade>(Scene.Throw(S::Secondary, Origin));
	Grenade->SetGrenadeExplosionTimer(0.0f);
	TestFalse(TEXT("Zero configured shards disables splitting on the next launch"), bool(TActorIterator<AArenaGrenadeBase>(Scene.World)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaTacticalCommandTest, "Arena.Progression.Combat.TacticalCommandsWithoutProgression",
	ArenaProgressionCombat::Flags)

bool FArenaTacticalCommandTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoProgression))
	{
		return false;
	}

	const auto* Air = LoadObject<UArenaGrenadeDefinitionData>(nullptr, TEXT("/Game/Blueprints/Weapon/Progression/DA_TDM_Air2.DA_TDM_Air2"));
	const auto* Unbound = GetDefault<UArenaGameplayAbility_GrenadeFire>();
	TestTrue(TEXT("An unbound ability has no inventory source or active command"),
		!Unbound->GetAssociatedItem() && !Unbound->GetTacticalCommand().Target);
	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Item = Inventory ? Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade) : nullptr;
	auto* Ability = UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player);
	if (!TestTrue(TEXT("The real secondary grant works without a talent tree"), Air && Item && Item->SetCurrentGrenadeDef(Air) &&
		Ability && Ability->GetCurrentAbilitySpec() && Ability->GetAssociatedItem() == Item))
	{
		return false;
	}

	const FGameplayAbilitySpecHandle Handle = Ability->GetCurrentAbilitySpecHandle();
	FGameplayAbilityActorInfo* Info = Scene.ASC->AbilityActorInfo.Get();
	auto ReadInput = [&]()
	{
		FGameplayEventData Input;
		Ability->BuildInputEvent(*Ability->GetCurrentAbilitySpec(), Input);
		return Input;
	};
	auto Replay = [&](const FGameplayEventData& Input)
	{
		return Scene.ASC->TriggerAbilityFromGameplayEvent(Handle, Info, Input.EventTag, &Input, *Scene.ASC);
	};
	auto* Source = CastChecked<UArenaTacticalGrenadeItemInstance>(Item);
	auto Launch = [&](float Offset)
	{
		const FTransform Start(FVector(Offset, 0, 650));
		auto* Shot = Cast<AArenaTacticalGrenade>(UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(
			Scene.World, Start, Air, Scene.PC->PlayerState, Scene.Player));
		Source->TrackGrenade(Shot);
		return Shot;
	};

	const FGameplayEventData InitialThrow = ReadInput();
	Ability->ApplyCooldown(Handle, Info, FGameplayAbilityActivationInfo());
	const auto Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(TAG_GrenadeSlot_2));
	const auto Cooldowns = Scene.ASC->GetActiveEffects(Query);
	if (!TestEqual(TEXT("Secondary cooldown is running"), Cooldowns.Num(), 1))
	{
		return false;
	}

	AArenaTacticalGrenade* First = Launch(0.0f);
	const FGameplayEventData OldSuspend = ReadInput();
	const FGameplayTag Secondary = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special"));
	Scene.PC->Input_AbilityInputTagPressed(Secondary);
	AArenaTacticalGrenade* Current = Launch(300.0f);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.PC->Input_AbilityInputTagReleased(Secondary);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	TestTrue(TEXT("A queued press never retargets a newly launched grenade"), IsValid(Current) && !Current->IsSuspended());
	const FGameplayEventData Suspend = ReadInput();
	if (!TestTrue(TEXT("The secondary item owns the command outside GA activation"), First && Current && OldSuspend.Target.Get() == First &&
		UArenaTacticalGrenadeItemInstance::Find(Scene.Player) == Source && Source->GetCommand().Target == Current &&
		Suspend.Target.Get() == Current && Ability->ShouldAbilityRespondToEvent(Info, &Suspend)))
	{
		return false;
	}
	auto* Unrelated = UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(Scene.World,
		FTransform(FVector(900, 0, 650)), Air, Scene.PC->PlayerState, Scene.Player);
	TestTrue(TEXT("Attribution to the same pawn cannot take control away from the throwing item"),
		IsValid(Unrelated) && Source->GetCommand().Target == Current && Ability->ShouldAbilityRespondToEvent(Info, &Suspend));
	if (Unrelated)
	{
		Unrelated->Destroy();
	}
	FGameplayEventData WrongTarget = Suspend;
	WrongTarget.Target = First;
	TestFalse(TEXT("A different live projectile with the right action and revision is rejected"), Replay(WrongTarget));
	FGameplayEventData WrongVersion = Suspend;
	++WrongVersion.InstancedEventData.GetMutable<FArenaTacticalInput>().Revision;
	TestFalse(TEXT("The right target and action cannot bypass the command revision"), Replay(WrongVersion));
	FGameplayEventData WrongAction = Suspend;
	WrongAction.InstancedEventData.GetMutable<FArenaTacticalInput>().Action = EArenaTacticalAction::Detonate;
	TestFalse(TEXT("Detonation cannot skip suspension"), Replay(WrongAction));
	TestFalse(TEXT("A late suspend cannot target a replacement"), Replay(OldSuspend));
	First->Destroy();
	TestTrue(TEXT("Destroying the previous projectile preserves the current action"),
		Ability->ShouldAbilityRespondToEvent(Info, &Suspend) && !Current->IsSuspended());

	Scene.ASC->AddLooseGameplayTag(ArenaGameplayTags::Gameplay_CombatInputBlocked);
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	Scene.ASC->RemoveLooseGameplayTag(ArenaGameplayTags::Gameplay_CombatInputBlocked);
	TestFalse(TEXT("Blocked combat input cannot suspend"), Current->IsSuspended());
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	if (!TestTrue(TEXT("A fresh press suspends during cooldown"), IsValid(Current) && Current->IsSuspended() &&
		Ability->GetTacticalCommand().Action == EArenaTacticalAction::Detonate))
	{
		return false;
	}
	TestFalse(TEXT("A duplicate suspend cannot become detonation"), Replay(Suspend));
	const FGameplayEventData Detonate = ReadInput();
	TestTrue(TEXT("The next action retains the live target"), IsValid(Current) && Detonate.Target.Get() == Current);
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	TestFalse(TEXT("An immediate fresh press detonates"), IsValid(Current));
	TestTrue(TEXT("The original cooldown remains the only cooldown"), Scene.ASC->GetActiveEffects(Query) == Cooldowns);
	Scene.ASC->RemoveActiveGameplayEffect(Cooldowns[0]);
	TestFalse(TEXT("An expired target cannot turn detonation into a throw"), Replay(Detonate));
	TestFalse(TEXT("Old suspend stays invalid after cooldown"), Replay(Suspend));
	TestFalse(TEXT("An earlier throw cannot be replayed after the flight"), Replay(InitialThrow));
	TestFalse(TEXT("No rejected input starts another cooldown"), Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));

	auto* Orphan = Launch(600.0f);
	const FGameplayEventData BeforeRelease = ReadInput();
	if (!TestTrue(TEXT("A new projectile can be controlled"), Orphan && BeforeRelease.Target.Get() == Orphan))
	{
		return false;
	}
	Orphan->SetGrenadeExplosionTimer(0.2f);
	Scene.PC->UnPossess();
	TestTrue(TEXT("Control is revoked while the grenade keeps its fuse"),
		IsValid(Orphan) && !Scene.ASC->FindAbilitySpecFromHandle(Handle) && !UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player));
	Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home + FVector(0, 500, 0));
	auto* Replacement = UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player);
	TestTrue(TEXT("The next life cannot control the old grenade"), Replacement &&
		Replacement->GetTacticalCommand().Action == EArenaTacticalAction::Throw &&
		!Replacement->ShouldAbilityRespondToEvent(Info, &BeforeRelease));
	Scene.Tick(12);
	TestFalse(TEXT("The abandoned projectile expires on its original fuse"), IsValid(Orphan));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionTrapTest, "Arena.Progression.Combat.TripwireAndFire", ArenaProgressionCombat::Flags)

bool FArenaProgressionTrapTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Trap1"), TEXT("Trap2"), TEXT("Trap3"), TEXT("Fire")}))
	{
		return false;
	}
	Scene.Box(FVector(0, -230, 200), FVector(100, 10, 200));
	auto* Trap = CastChecked<AArenaTacticalGrenade>(Scene.Throw(S::Secondary, FVector(0, 0, 180), FRotator(-90, 0, 0)));
	Scene.Tick(10);
	TestTrue(TEXT("Stops on first floor contact"), Trap->IsGrounded() && Trap->GetActorLocation().Z < 20);
	TestTrue(TEXT("Wall clips one end of the eight metre wire"), FMath::IsNearlyEqual(Trap->GetWireSpan(), 620.0f, 3.0f));
	TestFalse(TEXT("No spurious alarms"), Trap->IsAlarmed());
	Scene.Enemy->SetActorLocation(FVector(0, 360, 98));
	Scene.Tick(4);
	TestTrue(TEXT("Wire trips beyond the two metre sensor"), Trap->IsAlarmed());
	Scene.Tick(12);
	TestTrue(TEXT("Alarm gives a 0.4 second warning"), IsValid(Trap));
	Scene.Tick(8);
	TestFalse(TEXT("Alarm detonates before normal expiry"), IsValid(Trap));
	TActorIterator<AArenaGroundAreaEffect> Fire(Scene.World);
	if (!TestTrue(TEXT("Fire actually spawned"), bool(Fire)))
	{
		return false;
	}
	const FArenaGroundAreaSettings& Settings = Fire->GetSettings();
	TestTrue(TEXT("Fire is a clipped strip"), Settings.StripHalfWidth > 0.0f && FMath::IsNearlyEqual(Settings.Radius, 310.0f, 3.0f));
	TestEqual(TEXT("Fire lifetime"), Settings.Lifetime, 6.0f);
	Scene.Tick(45);
	TestTrue(TEXT("Fire spreads along the wire"), Fire->IsInArea(FVector(0, 250, 90), 25.0f, 90.0f));
	TestFalse(TEXT("Fire does not spread perpendicular to the wire"), Fire->IsInArea(FVector(240, 0, 90), 25.0f, 90.0f));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionRollTest, "Arena.Progression.Combat.RollProtectionAndReload", ArenaProgressionCombat::Flags)

bool FArenaProgressionRollTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Roll")}))
	{
		return false;
	}
	const TSubclassOf<UGameplayEffect> Cooldown = LoadClass<UGameplayEffect>(nullptr,
		TEXT("/Game/Blueprints/AbilitySystem/GameplayEffects/Cooldown/GE_Grenade_Cooldown.GE_Grenade_Cooldown_C"));
	if (!TestNotNull(TEXT("Grenade cooldown"), Cooldown.Get()))
	{
		return false;
	}
	auto Cool = [&](FGameplayTag Slot)
	{
		FGameplayEffectSpec Spec(GetDefault<UGameplayEffect>(Cooldown), Scene.ASC->MakeEffectContext(), 1.0f);
		Spec.DynamicGrantedTags.AddTag(Slot);
		Spec.SetSetByCallerMagnitude(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Grenade")), 4.0f);
		Scene.ASC->ApplyGameplayEffectSpecToSelf(Spec);
	};
	Cool(TAG_GrenadeSlot_1);
	Cool(TAG_GrenadeSlot_2);
	if (!Scene.Buy(*this, {TEXT("Bounce1"), TEXT("Air1"), TEXT("Refresh")}))
	{
		return false;
	}
	TestTrue(TEXT("Purchasing an upgrade does not clear either cooldown"),
		Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1) && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));
	Scene.Input(TEXT("InputTag.Mobility"));
	TestEqual(TEXT("Roll adds its own protection while in the chamber"), Scene.ASC->GetTagCount(TAG_Gameplay_DamageImmunity), 2);
	TestTrue(TEXT("The chamber GE still grants permission when the roll starts"), Scene.Shop->CanShop());
	Scene.Shop->RequestPurchase(TEXT("Bounce2"));
	TestTrue(TEXT("Cannot change the kit while an item ability is active"), Scene.Shop->GetSnapshot().Balance == 24 &&
		!Scene.Shop->GetSnapshot().Owned.Contains(TEXT("Bounce2")));
	TestFalse(TEXT("Roll reset the primary only"), Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1));
	TestTrue(TEXT("Secondary unaffected"), Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));
	Scene.Tick(21);
	TestTrue(TEXT("Roll displaces the player"), Scene.Player->GetActorLocation().X > Scene.Home.X + 200);
	TestFalse(TEXT("Rolling out removes the chamber tag"), Scene.ASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanShop));
	TestEqual(TEXT("Only roll protection remains before half a second"), Scene.ASC->GetTagCount(TAG_Gameplay_DamageImmunity), 1);
	Scene.Tick(8);
	TestFalse(TEXT("No immunity after half a second"), Scene.ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
	const FGameplayTag RollCooldown = FGameplayTag::RequestGameplayTag(TEXT("Cooldown.DodgeRoll"));
	TestTrue(TEXT("Cooldown persists after rolling"), Scene.ASC->HasMatchingGameplayTag(RollCooldown));
	Scene.Input(TEXT("InputTag.Mobility"));
	TestFalse(TEXT("A repeated press during cooldown grants no immunity"), Scene.ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
	Scene.Tick(126);
	TestFalse(TEXT("Cooldown expires after three seconds"), Scene.ASC->HasMatchingGameplayTag(RollCooldown));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionKickTest, "Arena.Progression.Combat.RollKicksLiveGrenade", ArenaProgressionCombat::Flags)

bool FArenaProgressionKickTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Roll"), TEXT("Kick"), TEXT("Trap1"), TEXT("Trap2")}))
	{
		return false;
	}
	Scene.Player->SetActorLocation(FVector(0, 0, 98));
	auto* Grenade = CastChecked<AArenaTacticalGrenade>(Scene.Throw(S::Secondary, FVector(215, 0, 90), FRotator(-90, 0, 0)));
	Grenade->SetGrenadeExplosionTimer(0.70f);
	Scene.Tick(7);
	TestTrue(TEXT("Grenade grounded"), Grenade->IsGrounded());
	Scene.Input(TEXT("InputTag.Mobility"));
	Scene.Tick(17);
	TestTrue(TEXT("Roll kicks the grenade forward off the ground"), IsValid(Grenade) && !Grenade->IsGrounded() &&
		Grenade->GetActorLocation().X > 320.0 && Grenade->GetActorLocation().Z > 20.0);
	Scene.Tick(13);
	TestFalse(TEXT("Kicking keeps the original fuse"), IsValid(Grenade));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionDashTest, "Arena.Progression.Combat.DashWallAndDataReturn", ArenaProgressionCombat::Flags)

bool FArenaProgressionDashTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	{
		FMatchScene Scene;
		if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Dash"), TEXT("WallJump")}))
		{
			return false;
		}
		Scene.LeaveChamber();
		Scene.Box(Scene.Player->GetActorLocation() + FVector(250, 0, 200), FVector(20, 1000, 300));
		Scene.Input(TEXT("InputTag.Mobility"));
		Scene.Tick(17);
		TestTrue(TEXT("Dash hits vertical wall and launches upward"), Scene.Player->GetActorLocation().Z > 220.0);
		TestFalse(TEXT("Dash does not give roll protection"), Scene.ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
	}

	for (float Window : {1.0f, 1.5f})
	{
		FMatchScene Scene;
		if (!Scene.Start(*this))
		{
			return false;
		}
		FArenaTalentNode* Rank = Scene.Tree->Nodes.FindByPredicate([](const FArenaTalentNode& Node) { return Node.Id == TEXT("Return"); });
		Rank->Modifiers.Add(M::ReturnWindowSeconds, Window);
		if (!Scene.Buy(*this, {TEXT("Dash"), TEXT("Return")}))
		{
			return false;
		}

		const FVector Origin = Scene.Player->GetActorLocation();
		Scene.PC->SetControlRotation(FRotator(40, 0, 0));
		Scene.Input(TEXT("InputTag.Mobility"));
		Scene.Tick(11);
		TestTrue(TEXT("Aimed dash travels upward"), Scene.Player->GetActorLocation().Z > Origin.Z + 100);
		Scene.Tick(48);
		TestTrue(TEXT("Dash displaced the player"), FVector::Dist2D(Origin, Scene.Player->GetActorLocation()) > 200);
		Scene.Input(TEXT("InputTag.Mobility"));
		Scene.Tick(2);
		const bool bReturned = FVector::Dist2D(Origin, Scene.Player->GetActorLocation()) < 10;
		TestEqual(TEXT("Second press at 1.18s only returns with the 1.5s data variant"), bReturned, Window > 1.18f);
		TestTrue(TEXT("Return does not reset dash"), Scene.ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Dash"))));
	}
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionSpiderTest, "Arena.Progression.Combat.SpiderChaseAmbushAndFire", ArenaProgressionCombat::Flags)

bool FArenaProgressionSpiderTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	for (const bool bAmbush : {true, false})
	{
		FMatchScene Scene;
		if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Spider"), bAmbush ? TEXT("Ambush") : TEXT("SpiderFire")}))
		{
			return false;
		}
		Scene.Player->SetActorLocation(FVector(0, 0, 98));
		Scene.Enemy->SetActorLocation(FVector(1700, 0, 98));
		UArenaDeploymentBehaviorComponent* Behavior = Scene.Deploy(*this);
		if (!Behavior)
		{
			return false;
		}
		AActor* Spider = Behavior->GetOwner();
		AAIController* AI = Cast<AAIController>(CastChecked<APawn>(Spider)->GetController());
		TestNotNull(TEXT("Spider has an AI controller"), AI);
		const FVector Start = Spider->GetActorLocation();
		Scene.Tick(38);
		const FVector Position = Spider->GetActorLocation();
		TestTrue(TEXT("Only an ambushing spider stays put"), bAmbush ? FVector::Dist2D(Start, Position) < 5.0 : Position.X > Start.X + 100.0);
		if (bAmbush)
		{
			Scene.Box(Position + FVector(0, -105, 0), FVector(75, 10, 190));
			Scene.SpawnPlayer(Scene.SpawnController(2), FVector(Position.X, Position.Y - 195, 98));
			Scene.Tick(7);
			TestFalse(TEXT("Ambush ignores a closer target behind cover"), Behavior->IsPouncing());
		}
		Scene.Enemy->SetActorLocation(FVector(Position.X + 250, Position.Y, 98));
		Scene.Tick(8);
		TestTrue(TEXT("Spider pounces within range"), Behavior->IsPouncing());
		const float Before = UArenaHealthComponent::FindHealthComponent(Scene.Enemy)->GetHealth();
		Scene.Tick(22);
		TestFalse(TEXT("Spider detonates after its leap"), IsValid(Spider));
		TestFalse(TEXT("Detonation releases the spider controller"), IsValid(AI));
		TestTrue(TEXT("Spider inflicts damage"), UArenaHealthComponent::FindHealthComponent(Scene.Enemy)->GetHealth() < Before);
		TActorIterator<AArenaGroundAreaEffect> Area(Scene.World);
		TestEqual(TEXT("Only the fire upgrade leaves a hazard"), bool(Area), !bAmbush);
		if (Area)
		{
			TestEqual(TEXT("Spider fire radius"), Area->GetSettings().Radius, 300.0f);
			TestEqual(TEXT("Spider fire lifetime"), Area->GetSettings().Lifetime, 6.0f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSpiderControllerLifetimeTest, "Arena.Progression.Combat.SpiderControllerLifetime", ArenaProgressionCombat::Flags)

bool FArenaSpiderControllerLifetimeTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	TGuardValue<uint64> RestoreFrame(GFrameCounter, GFrameCounter);
	for (bool bDetach : {false, true})
	{
		FMatchScene Scene;
		if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Spider"), TEXT("Ambush")}))
		{
			return false;
		}
		Scene.Player->SetActorLocation(FVector(0, 0, 98));
		auto* Behavior = Scene.Deploy(*this);
		APawn* Spider = Behavior ? Cast<APawn>(Behavior->GetOwner()) : nullptr;
		auto* AI = Spider ? Cast<AAIController>(Spider->GetController()) : nullptr;
		if (!TestTrue(TEXT("The deployment has an AI controller and a finite lifespan"), AI && Spider->GetLifeSpan() > 0.0f))
		{
			return false;
		}
		if (bDetach)
		{
			AI->UnPossess();
		}
		Scene.Tick(FMath::CeilToInt(Spider->GetLifeSpan() / 0.02f) + 2);
		TestFalse(TEXT("An idle spider expires without a target"), IsValid(Spider));
		TestFalse(TEXT("An expired spider leaves no controller even if detached"), IsValid(AI));
		TestFalse(TEXT("Expiry leaves no AI in the world"), bool(TActorIterator<AAIController>(Scene.World)));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionDroneTest, "Arena.Progression.Combat.DronePatterns", ArenaProgressionCombat::Flags)

bool FArenaProgressionDroneTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	for (FName Upgrade : {FName(), FName(TEXT("Turn")), FName(TEXT("Target"))})
	{
		FMatchScene Scene;
		if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Drone")}) || (!Upgrade.IsNone() && !Scene.Buy(*this, {Upgrade})))
		{
			return false;
		}
		Scene.Player->SetActorLocation(FVector(0, 0, 98));
		Scene.PC->SetControlRotation(FRotator::ZeroRotator);
		Scene.Tick(2);
		if (Upgrade == TEXT("Target"))
		{
			Scene.Box(FVector(800, 0, 150), FVector(10, 2000, 150));
		}
		UArenaDeploymentBehaviorComponent* Behavior = Scene.Deploy(*this);
		if (!Behavior)
		{
			return false;
		}
		AActor* Drone = Behavior->GetOwner();
		const FVector Start = Drone->GetActorLocation();
		const UArenaGrenadeDefinitionData* Payload = Scene.Shop->Resolve(S::Deployment).Deployment->Payload;
		double Previous = 0;
		for (int32 Drop = 1; Drop <= 6; ++Drop)
		{
			Scene.Tick(50);
			int32 ActiveDrops = 0;
			for (TActorIterator<AArenaGrenadeBase> It(Scene.World); It; ++It)
			{
				if (It->GetGrenadeDefinitionData() == Payload)
				{
					++ActiveDrops;
					const double Travel = It->GetActorLocation().X - Start.X;
					if (Upgrade == TEXT("Target"))
					{
						TestTrue(TEXT("Drops over the aimed surface"), FMath::IsNearlyEqual(It->GetActorLocation().X, 790.0, 15.0));
					}
					else
					{
						const bool bReturning = Upgrade == TEXT("Turn") && Drop > 3;
						TestTrue(TEXT("Drops progress along the configured path"), bReturning ? Travel < Previous - 400 : Travel > Previous + 400);
					}
					Previous = Travel;
					TestTrue(TEXT("Caster ASC remains the damage source"), It->GetSourceAbilitySystem() == Scene.ASC);
				}
			}
			TestEqual(TEXT("One grenade in flight per interval"), ActiveDrops, 1);
			if (Drop < 6 && IsValid(Behavior))
			{
				TestEqual(TEXT("Timed drop count"), Behavior->GetDropCount(), Drop);
			}
		}
		TestFalse(TEXT("Drone exits after sixth drop"), IsValid(Drone));
		Scene.Tick(40);
		TestFalse(TEXT("Dropped grenades detonate on the floor"), bool(TActorIterator<AArenaGrenadeBase>(Scene.World)));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionShieldTest, "Arena.Progression.Combat.ShieldSurfaceFollowAndRepel", ArenaProgressionCombat::Flags)

bool FArenaProgressionShieldTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	for (const bool bFollow : {true, false})
	{
		FMatchScene Scene;
		if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Shield"), bFollow ? TEXT("Follow") : TEXT("Repel")}))
		{
			return false;
		}
		Scene.Player->SetActorLocation(FVector(0, 0, 98));
		Scene.Enemy->SetActorLocation(FVector(140, 0, 98));
		UArenaDeploymentBehaviorComponent* Behavior = Scene.Deploy(*this);
		if (!Behavior)
		{
			return false;
		}
		AActor* Shield = Behavior->GetOwner();
		const FVector Center = Shield->GetActorLocation();
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(ProgressionShieldTest), false, Scene.Player);
		Query.AddIgnoredActor(Scene.Enemy);
		for (bool bInside : {false, true})
		{
			const FVector Edge = Center + FVector(0, 700, 0);
			const bool bHit = Scene.World->LineTraceSingleByChannel(Hit, bInside ? Center : Edge, bInside ? Edge : Center, ECC_GameTraceChannel1, Query);
			TestTrue(TEXT("Projectile channel blocked both ways at 3.3 metres"), bHit && Hit.GetActor() == Shield &&
				FMath::IsNearlyEqual(FVector::Distance(Hit.ImpactPoint, Center), 330.0, 6.0));
		}
		TestFalse(TEXT("Shield ignores pawns"), Scene.World->LineTraceTestByChannel(Center, Center + FVector(0, 700, 0), ECC_Pawn, Query));
		AArenaGrenadeBase* Inside = Scene.Throw(S::Primary, Center + FVector(0, 80, 0), FRotator(0, 90, 0));
		AArenaGrenadeBase* Outside = Scene.Throw(S::Primary, Center - FVector(0, 625, 0), FRotator(0, 90, 0));
		Scene.Tick(6);
		TestTrue(TEXT("Outgoing and incoming blades both detonate"), !IsValid(Inside) && !IsValid(Outside));
		Scene.Player->SetActorLocation(FVector(0, -700, 98));
		Scene.Tick(16);
		TestTrue(TEXT("Only the follow variant changes position"), bFollow ?
			FVector::Dist2D(Shield->GetActorLocation(), Scene.Player->GetActorLocation()) < 5.0 :
			FVector::Dist2D(Shield->GetActorLocation(), Center) < 5.0);
		TestEqual(TEXT("Only the repel variant pushes enemies outside"), Scene.Enemy->GetActorLocation().X > 330.0, !bFollow);
		Scene.Tick(280);
		TestFalse(TEXT("Shield expires after six seconds"), IsValid(Shield));
	}
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionTrapSplitTest, "Arena.Progression.Combat.TrapSplitAndDeadlines", ArenaProgressionCombat::Flags)

bool FArenaProgressionTrapSplitTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Trap1"), TEXT("Trap2")}))
	{
		return false;
	}
	AArenaTacticalGrenade* Trap = CastChecked<AArenaTacticalGrenade>(Scene.Throw(S::Secondary, FVector(0, 0, 180), FRotator(-90, 0, 0)));
	Trap->SetGrenadeExplosionTimer(0.35f);
	Scene.Tick(7);
	Scene.Enemy->SetActorLocation(FVector(160, 0, 98));
	Scene.Tick(3);
	TestTrue(TEXT("Sensor triggers without a wire"), Trap->IsAlarmed() && Trap->GetWireSpan() == 0.0f);
	Scene.Enemy->SetActorLocation(FVector(4000, 2000, 98));
	Scene.Tick(9);
	TestFalse(TEXT("The original fuse can beat the alarm"), IsValid(Trap));

	if (!Scene.Buy(*this, {TEXT("Trap3"), TEXT("Split")}))
	{
		return false;
	}

	for (bool bAlert : {false, true})
	{
		Trap = CastChecked<AArenaTacticalGrenade>(Scene.Throw(S::Secondary, FVector(0, 0, 180), FRotator(-90, 0, 0)));
		Scene.Tick(8);
		if (bAlert)
		{
			Scene.Enemy->SetActorLocation(FVector(0, 335, 98));
			Scene.Tick(4);
			TestTrue(TEXT("Trap recorded a wire crossing"), Trap->IsAlarmed());
			Scene.Enemy->SetActorLocation(FVector(3500, -1100, 98));
		}

		Trap->SetGrenadeExplosionTimer(0);
		int32 Shards = 0;
		FVector Sum = FVector::ZeroVector;
		for (TActorIterator<AArenaGrenadeBase> It(Scene.World); It; ++It)
		{
			if (It->GetGrenadeDefinitionData() == Scene.Shop->Resolve(S::Secondary).Grenade->Tactical.Submunition)
			{
				++Shards;
				const FVector Direction = It->GetActorForwardVector();
				TestTrue(TEXT("Landed shards fan out above ground"), Direction.Z > 0);
				if (bAlert)
				{
					TestTrue(TEXT("Aimed at the stored alarm location, not the fleeing target"), Direction.Y > 0.7);
				}
				Sum += Direction;
			}
		}
		TestEqual(TEXT("Three contact shards"), Shards, 3);
		if (!bAlert)
		{
			TestTrue(TEXT("Untriggered trap splits evenly around the landing point"), Sum.Size2D() < 0.01);
		}
		Scene.Tick(50);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionAirFireTest, "Arena.Progression.Combat.AirFireCoverAndTeams", ArenaProgressionCombat::Flags)

bool FArenaProgressionAirFireTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Air1"), TEXT("Air2"), TEXT("Air3"), TEXT("Fire")}))
	{
		return false;
	}
	AArenaPlayerController* Friendly = Scene.SpawnController(1);
	AArenaCharacter* Ally = Scene.SpawnPlayer(Friendly, FVector(0, 175, 98));
	Scene.Enemy->SetActorLocation(FVector(180, 0, 98));
	Scene.Box(FVector(95, 0, 230), FVector(6, 70, 230));
	Scene.Tick(3);
	AArenaTacticalGrenade* Grenade = CastChecked<AArenaTacticalGrenade>(Scene.Throw(S::Secondary, FVector(0, 0, 275)));
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	Scene.Tick(32);
	TestTrue(TEXT("Pull respects cover and allied team"), Scene.Enemy->GetActorLocation().X > 175 && Ally->GetActorLocation().Y > 170);
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	TestFalse(TEXT("Remote detonation"), IsValid(Grenade));
	Scene.Tick(44);
	TActorIterator<AArenaGroundAreaEffect> Area(Scene.World);
	if (!TestTrue(TEXT("Airburst fire projects onto the floor"), bool(Area)))
	{
		return false;
	}
	TestTrue(TEXT("Airburst stays circular"), Area->GetSettings().Radius == 300.0f && Area->GetSettings().StripHalfWidth == 0.0f);
	TestTrue(TEXT("Circular fire reaches ally's position"), Area->IsInArea(Ally->GetActorLocation(), 32.0f, 96.0f));
	TestEqual(TEXT("Blast and fire both ignore allies"), UArenaHealthComponent::FindHealthComponent(Ally)->GetHealth(), 100.0f);
	TestEqual(TEXT("No credit for a covered target or friendly"), Scene.Shop->GetSnapshot().Balance, 25);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionContactTest, "Arena.Progression.Combat.RecallContactAndUpgrade", ArenaProgressionCombat::Flags)

bool FArenaProgressionContactTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	for (const float Step : {1.0f / 30.0f, 1.0f / 120.0f})
	{
		FMatchScene Scene;
		if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Recall1")}))
		{
			return false;
		}
		Scene.Enemy->SetActorLocation(FVector(425, 0, 98));
		AArenaCharacter* Ally = Scene.SpawnPlayer(Scene.SpawnController(1), FVector(260, 0, 98));
		AArenaReturningShuriken* Blade = Cast<AArenaReturningShuriken>(Scene.Throw(S::Primary, FVector(0, 0, 115)));
		for (int32 Frame = 0; Frame < FMath::CeilToInt(0.2f / Step); ++Frame)
		{
			++GFrameCounter;
			Scene.World->Tick(LEVELTICK_All, Step);
		}
		TestTrue(TEXT("First rank stops without an explosion on the opponent"), IsValid(Blade) && Blade->IsStuck());
		TestEqual(TEXT("Ally does not block the blade"), UArenaHealthComponent::FindHealthComponent(Ally)->GetHealth(), 100.0f);
		TestEqual(TEXT("Contact definition gives equal damage at 30 and 120 Hz"), UArenaHealthComponent::FindHealthComponent(Scene.Enemy)->GetHealth(), 50.0f);
		TestEqual(TEXT("A nonlethal hit does not award points"), Scene.Shop->GetSnapshot().Balance, 33);

		Scene.Enemy->SetActorLocation(FVector(-600, 0, 98));
		Scene.Input(TEXT("InputTag.Grenade.Primary"));
		Scene.Tick(30);
		TestFalse(TEXT("First rank stops on an enemy during the return"), IsValid(Blade));
		TestEqual(TEXT("Second contact deals the remaining damage"), UArenaHealthComponent::FindHealthComponent(Scene.Enemy)->GetHealth(), 0.0f);
		TestEqual(TEXT("One lethal return pays only once"), Scene.Shop->GetSnapshot().Balance, 35);
		TestFalse(TEXT("No free bonus at first rank"), UArenaShurikenItemInstance::Find(Scene.Player)->GetCommand().Action == EArenaBladeAction::Bonus);
		if (!Scene.Buy(*this, {TEXT("Recall2")}))
		{
			return false;
		}
		TestTrue(TEXT("Next purchase selects the lethal definition while retaining manual recall"),
			Scene.Shop->Resolve(S::Primary).Grenade->Shuriken.bManualRecall &&
			Scene.Shop->Resolve(S::Primary).Grenade->Shuriken.PierceEnemies == 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionWarmupTest, "Arena.Progression.Rules.Warmup", ArenaProgressionCombat::Flags)

bool FArenaProgressionWarmupTest::RunTest(const FString& Parameters)
{
	ArenaProgressionCombat::FMatchScene Scene;
	return Scene.Start(*this, ArenaProgressionCombat::ESceneSetup::Warmup);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionChamberPossessionTest, "Arena.Progression.Rules.ChamberPossession", ArenaProgressionCombat::Flags)

bool FArenaProgressionChamberPossessionTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoSpawningRule))
	{
		return false;
	}

	const FGameplayTag ShopTag = ArenaGameplayTags::Gameplay_Progression_CanShop;
	AArenaCharacter* Previous = Scene.Player;
	Scene.PC->UnPossess();
	TestFalse(TEXT("Unpossessing inside the chamber removes both grants from the player state"),
		Scene.ASC->HasMatchingGameplayTag(ShopTag) || Scene.ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
	Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home + FVector(0, 800, 0));
	Scene.Tick(3);
	TestFalse(TEXT("A new avatar outside the chamber inherits neither grant"),
		Scene.Shop->CanShop() || Scene.ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
	Previous->SetActorLocation(Scene.Home + FVector(0, 100, 0));
	Scene.Player->SetActorLocation(Scene.Home - FVector(0, 100, 0));
	Scene.Tick(3);
	Previous->Destroy();
	Scene.Tick(3);
	TestTrue(TEXT("A late overlap exit from the old avatar cannot revoke the new grants"),
		Scene.Shop->CanShop() && Scene.ASC->GetTagCount(ShopTag) == 1 && Scene.ASC->GetTagCount(TAG_Gameplay_DamageImmunity) == 1);
	Scene.Chamber->Destroy();
	Scene.Tick(3);
	TestFalse(TEXT("Destroying the volume also clears the occupant grants"),
		Scene.ASC->HasMatchingGameplayTag(ShopTag) || Scene.ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionChamberEffectTest, "Arena.Progression.Rules.ChamberEffectRequired", ArenaProgressionCombat::Flags)

bool FArenaProgressionChamberEffectTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	const FGameplayTag ShopTag = ArenaGameplayTags::Gameplay_Progression_CanShop;
	const FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(ShopTag));
	const TArray<FActiveGameplayEffectHandle> Effects = Scene.ASC->GetActiveEffects(Query);
	if (!TestEqual(TEXT("Exactly one chamber effect grants the tag"), Effects.Num(), 1))
	{
		return false;
	}
	const FActiveGameplayEffect* ChamberEffect = Scene.ASC->GetActiveGameplayEffect(Effects[0]);
	TestTrue(TEXT("The granting effect originates from this room"),
		ChamberEffect && ChamberEffect->Spec.GetContext().GetSourceObject() == Scene.Chamber);

	// Strip the effect without changing the capsule overlap.
	const FArenaProgressionSnapshot& State = Scene.Shop->GetSnapshot();
	const uint32 RevisionBefore = State.Revision;
	const int32 BalanceBefore = State.Balance;
	UArenaInventoryManagerComponent* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	const TArray<UArenaInventoryItemInstance*> ItemsBefore = Inventory->GetAllItems();
	Scene.ASC->RemoveActiveGameplayEffect(Effects[0]);
	TestTrue(TEXT("The capsule still overlaps the room"), Scene.Player->GetCapsuleComponent()->IsOverlappingActor(Scene.Chamber));
	TestFalse(TEXT("Removing the GE leaves no loose permission tag"), Scene.ASC->HasMatchingGameplayTag(ShopTag));
	TestFalse(TEXT("Removing the GE also removes protection"), Scene.ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
	TestFalse(TEXT("Physical overlap alone cannot open the tree"), Scene.Shop->CanOpenTalentTree());
	TestFalse(TEXT("The server requires the chamber effect"), Scene.Shop->CanShop());
	Scene.Shop->RequestPurchase(TEXT("Roll"));
	TestTrue(TEXT("A purchase without the GE cannot spend, grant or change the revision"),
		State.Balance == BalanceBefore && State.Owned.IsEmpty() && State.Revision == RevisionBefore && Inventory->GetAllItems() == ItemsBefore);

	Scene.LeaveChamber();
	TestFalse(TEXT("Leaving after GE removal keeps shopping disabled"), Scene.Shop->CanShop());
	Scene.Player->SetActorLocation(Scene.Home);
	Scene.Tick(2);
	TestTrue(TEXT("Re-entry restores both room tags"), Scene.ASC->HasMatchingGameplayTag(ShopTag) &&
		Scene.ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
	TestTrue(TEXT("Walking back in allows opening the tree without respawning"),
		Scene.Shop->CanOpenTalentTree() && State.Revision == RevisionBefore);
	const FArenaTalentNode* Roll = Scene.Tree->FindNode(TEXT("Roll"));
	if (!TestNotNull(TEXT("Roll node"), Roll) || !Scene.Buy(*this, {TEXT("Roll")}))
	{
		return false;
	}
	TestTrue(TEXT("Re-entry allows buying the item at its configured cost"),
		State.Balance == BalanceBefore - Roll->Cost && State.Owned.Num() == 1 && State.Revision == RevisionBefore + 1 &&
		Inventory->GetTotalItemCountByDefinition(Roll->Item) == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionSharedGrantsTest, "Arena.Progression.Rules.OtherModesKeepLoadouts", ArenaProgressionCombat::Flags)

bool FArenaProgressionSharedGrantsTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoSpawningRule))
	{
		return false;
	}

	TestNull(TEXT("Controller has no free equip RPC"), Scene.ControllerClass->FindFunctionByName(TEXT("ClientCallUpdateLoadout")));
	TestNull(TEXT("Controller has no initial kit selection"), Scene.ControllerClass->FindPropertyByName(TEXT("InitiaLoadoutItems")));
	TestNull(TEXT("Controller has no mutable kit selection"), Scene.ControllerClass->FindPropertyByName(TEXT("CurrentLoadoutItems")));

	UArenaInventoryManagerComponent* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	const FArenaTalentNode* Roll = Scene.Tree->FindNode(TEXT("Roll"));
	const UArenaAbilitySet* PlayerSet = LoadObject<UArenaAbilitySet>(nullptr, TEXT("/Game/Blueprints/AbilitySystem/Data/DA_PlayerAbilitySet.DA_PlayerAbilitySet"));
	if (!TestNotNull(TEXT("Inventory component"), Inventory) || !TestNotNull(TEXT("Default player set"), PlayerSet) ||
		!TestTrue(TEXT("Roll has a shared item definition"), Roll && Roll->Item))
	{
		return false;
	}
	int32 PassiveActivations = 0;
	const FDelegateHandle Listener = Scene.ASC->AbilityActivatedCallbacks.AddLambda([this, &PassiveActivations](UGameplayAbility* Ability)
	{
		if (Ability->GetNetExecutionPolicy() == EGameplayAbilityNetExecutionPolicy::ServerInitiated)
		{
			++PassiveActivations;
			const FGameplayAbilitySpec* Spec = Ability->GetCurrentAbilitySpec();
			TestTrue(TEXT("A passive has a fast array identity before activation can send an RPC"), Spec && Spec->ReplicationID != INDEX_NONE);
		}
	});
	Scene.PC->GetArenaPlayerState()->AddAbilitySet(PlayerSet);
	Scene.ASC->AbilityActivatedCallbacks.Remove(Listener);
	TestTrue(TEXT("The production set activates a server-initiated passive during the grant"), PassiveActivations > 0);
	TestTrue(TEXT("Two grenades come from the player's definition"), Inventory->GetAllItems().Num() == 2);
	UArenaInventoryItemInstance* Item = UArenaSystemStatics::GiveItemDefinitionToPlayer(Scene.PC, Roll->Item);
	if (!TestNotNull(TEXT("Authority can still grant a single item"), Item))
	{
		return false;
	}
	const auto HasRoll = [&Scene, Item]()
	{
		return Scene.ASC->GetActivatableAbilities().ContainsByPredicate([Item](const FGameplayAbilitySpec& Spec)
		{
			return !Spec.PendingRemove && Spec.SourceObject.Get() == Item && Spec.Ability && Spec.Ability->GetClass()->GetFName() == TEXT("GA_TDM_Roll_C");
		});
	};
	TestTrue(TEXT("The item grants its own roll without a talent override"), HasRoll());
	TestTrue(TEXT("Room permissions and the shared H ability are independent of the spawning rule"),
		Scene.ASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanShop) && Scene.Shop->CanOpenTalentTree());
	Scene.Shop->RequestPurchase(TEXT("Dash"));
	Scene.Tick(2);
	TestTrue(TEXT("Insufficient points cannot replace a granted item"),
		Scene.Shop->GetSnapshot().Owned.IsEmpty() && Inventory->GetAllItems().Num() == 3 && HasRoll());

	Inventory->RemoveItemInstance(Item);
	TestFalse(TEXT("Removing the item revokes its ability"), HasRoll());
	TestTrue(TEXT("Item removal preserves both grenades"), Inventory->GetAllItems().Num() == 2);
	for (const FArenaAbilitySet_GameplayAbility& Grant : PlayerSet->GetAbilityGrants())
	{
		TestTrue(FString::Printf(TEXT("Player grant survives item removal: %s"), *GetNameSafe(Grant.Ability.Get())),
			Grant.Ability && Scene.ASC->FindAbilitySpecFromClass(Grant.Ability));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaCombatWithoutProgressionTest, "Arena.Progression.Combat.WithoutProgression", ArenaProgressionCombat::Flags)

bool FArenaCombatWithoutProgressionTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoProgression))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Gear = Scene.Player->FindComponentByClass<UArenaEquipmentManagerComponent>();
	if (!TestNotNull(TEXT("Controller inventory"), Inventory) || !TestNotNull(TEXT("Character equipment"), Gear))
	{
		return false;
	}

	auto CheckBaseKit = [&Scene, Inventory, this]()
	{
		TestEqual(TEXT("A fresh life receives only the default grenades"), Inventory->GetAllItems().Num(), 2);
		for (FName Input : {FName(TEXT("InputTag.Grenade.Primary")), FName(TEXT("InputTag.Grenade.Special"))})
		{
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Input);
			int32 Ready = 0;
			for (const FGameplayAbilitySpec& Spec : Scene.ASC->GetActivatableAbilities())
			{
				if (!Spec.PendingRemove && Spec.GetDynamicSpecSourceTags().HasTagExact(Tag))
				{
					const auto* Ability = Cast<UArenaGameplayAbility_GrenadeFire>(Spec.GetPrimaryInstance());
					const auto* Item = Inventory->FindGrantedItem(Input == TEXT("InputTag.Grenade.Primary") ?
						TAG_LoadoutType_Grenade_PrimaryGrenade : TAG_LoadoutType_Grenade_SecondaryGrenade);
					TestTrue(TEXT("The grant and ability reference this exact inventory item"),
						Item && Ability && Spec.SourceObject.Get() == Item && Ability->GetAssociatedItem() == Item);
					if (Ability && Ability->CanActivateAbility(Spec.Handle, Scene.ASC->AbilityActorInfo.Get(), nullptr, nullptr, nullptr))
					{
						++Ready;
					}
				}
			}
			TestEqual(FString::Printf(TEXT("Exactly one usable grant for %s"), *Input.ToString()), Ready, 1);
		}
	};
	CheckBaseKit();

	const auto PrimaryClass = Inventory->StartingLoadout.PrimaryItem;
	const FTransform PickupTransform(Scene.Home + FVector(0, 1200, 0));
	auto* Spawner = Scene.World->SpawnActorDeferred<AArenaWeaponSpawner>(AArenaWeaponSpawner::StaticClass(), PickupTransform);
	if (!TestNotNull(TEXT("Native weapon spawner"), Spawner))
	{
		return false;
	}
	auto* Pickup = NewObject<UArenaWeaponPickupDefinition>(Spawner);
	Pickup->InventoryItemDefinition = PrimaryClass;
	Spawner->SetPickupDefinition(Pickup);
	Spawner->FinishSpawning(PickupTransform);

	const auto BaseItems = Inventory->GetAllItems();
	const auto BaseEquipment = Gear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass());
	const int32 BaseGrantCount = Scene.ASC->GetActivatableAbilities().Num();
	TestNull(TEXT("Direct inventory additions cannot bypass slot exclusivity"), Inventory->AddItemDefinition(PrimaryClass));
	TestNull(TEXT("Combat slots cannot stack"), Inventory->AddItemDefinition(PrimaryClass, 2));
	TestFalse(TEXT("The spawner rejects a second primary"), Spawner->GiveWeapon(PrimaryClass, Scene.Player));
	TestTrue(TEXT("A rejected pickup preserves the original items, equipment and grants"),
		Inventory->GetAllItems() == BaseItems && Inventory->GetTotalItemCountByDefinition(PrimaryClass) == 1 &&
		Gear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass()) == BaseEquipment &&
		Scene.ASC->GetActivatableAbilities().Num() == BaseGrantCount && Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade));

	const TSubclassOf<UArenaInventoryItemDefinition> RollClass = LoadClass<UArenaInventoryItemDefinition>(nullptr,
		TEXT("/Game/Blueprints/Weapon/AbilityItem/Movement/ID_AbilityItem_DodgeRoll.ID_AbilityItem_DodgeRoll_C"));
	if (!TestNotNull(TEXT("Production roll item"), RollClass.Get()) ||
		!TestTrue(TEXT("The spawner grants a skill to an open slot"), Spawner->GiveWeapon(RollClass, Scene.Player)))
	{
		return false;
	}
	UArenaInventoryItemInstance* Roll = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
	if (!TestTrue(TEXT("The pickup adds exactly one roll item and ability"), Roll && Roll->GetItemDef() == RollClass &&
		Inventory->GetAllItems().Num() == BaseItems.Num() + 1 && Scene.ASC->GetActivatableAbilities().Num() == BaseGrantCount + 1))
	{
		return false;
	}
	const auto* RollSpec = Scene.ASC->GetActivatableAbilities().FindByPredicate([Roll](const FGameplayAbilitySpec& Spec)
	{
		return Spec.SourceObject.Get() == Roll;
	});
	const auto* Skill = RollSpec ? Cast<UArenaGameplayAbility_FromSkillItem>(RollSpec->GetPrimaryInstance()) : nullptr;
	FGameplayEventData BeforeChange;
	if (!TestTrue(TEXT("A granted movement skill accepts the current owner input"), Skill && Skill->BuildInputEvent(*RollSpec, BeforeChange) &&
		Skill->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &BeforeChange)))
	{
		return false;
	}
	FArenaMobilitySettings Alternate;
	Alternate.bRefreshPrimary = true;
	TestTrue(TEXT("A skill can be reconfigured independently of progression"), Roll->SetSkillSettings(Alternate));
	TestFalse(TEXT("A delayed skill input cannot run with a newer configuration"),
		Skill->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &BeforeChange));
	TestTrue(TEXT("Restoring a configuration still rejects the stale input"), Roll->SetSkillSettings(FArenaMobilitySettings()) &&
		!Skill->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &BeforeChange));
	Scene.Input(TEXT("InputTag.Mobility"));
	TestTrue(TEXT("Roll applies protection without a chamber"), Scene.ASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
	Scene.Tick(30);
	TestTrue(TEXT("Roll moves and commits its cooldown"), Scene.Player->GetActorLocation().X > Scene.Home.X + 200.0 &&
		Scene.ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.DodgeRoll"))));
	Inventory->RemoveItemInstance(Roll);
	TestFalse(TEXT("Removing roll revokes the grant"), Scene.ASC->GetActivatableAbilities().ContainsByPredicate(
		[Roll](const FGameplayAbilitySpec& Spec) { return Spec.SourceObject.Get() == Roll; }));

	Inventory->AddItemInstance(Roll, 1);
	TestTrue(TEXT("A retired skill instance cannot regain its grant via the raw instance API"),
		Inventory->GetTotalItemCountByDefinition(RollClass) == 0 && Scene.ASC->GetActivatableAbilities().Num() == BaseGrantCount);

	auto Grant = [&Scene](const TCHAR* Path)
	{
		return UArenaSystemStatics::GiveItemDefinitionToPlayer(Scene.PC, LoadClass<UArenaInventoryItemDefinition>(nullptr, Path));
	};
	if (!TestNotNull(TEXT("Grant dash to the vacated slot"),
		Grant(TEXT("/Game/Blueprints/Weapon/AbilityItem/Movement/ID_AbilityItem_Dash.ID_AbilityItem_Dash_C"))))
	{
		return false;
	}
	const FVector Start = Scene.Player->GetActorLocation();
	Scene.PC->SetControlRotation(FRotator(40, 0, 0));
	Scene.Input(TEXT("InputTag.Mobility"));
	Scene.Tick(11);
	TestTrue(TEXT("Dash uses the new source and aimed direction"), Scene.Player->GetActorLocation().Z > Start.Z + 100.0 &&
		Scene.ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Dash"))));
	Scene.Tick(50);
	Scene.PC->SetControlRotation(FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Grant deploy from a shield item"),
		Grant(TEXT("/Game/Blueprints/Weapon/AbilityItem/Deployment/ID_AbilityItem_DeployShield.ID_AbilityItem_DeployShield_C"))))
	{
		return false;
	}
	const UArenaDeploymentBehaviorComponent* Shield = Scene.Deploy(*this);
	TestTrue(TEXT("The equipped deploy item creates a shield for this pawn"), Shield && Shield->GetOwner()->GetInstigator() == Scene.Player);

	TArray<FGameplayAbilitySpecHandle> OldGrants;
	for (const FGameplayAbilitySpec& Spec : Scene.ASC->GetActivatableAbilities())
	{
		if (Spec.SourceObject.IsValid())
		{
			OldGrants.Add(Spec.Handle);
		}
	}
	TestEqual(TEXT("The four slots have item grants"), OldGrants.Num(), 4);

	// Keep the old pawn alive while its PlayerState and ASC move to the replacement.
	AArenaCharacter* OldPawn = Scene.Player;
	UArenaHealthComponent* OldHealth = UArenaHealthComponent::FindHealthComponent(OldPawn);
	Scene.PC->UnPossess();
	TestTrue(TEXT("Unpossess clears the inventory and equipment"), Inventory->GetAllItems().IsEmpty() &&
		Gear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass()).IsEmpty());
	for (FGameplayAbilitySpecHandle Handle : OldGrants)
	{
		TestNull(TEXT("All prior grants are revoked"), Scene.ASC->FindAbilitySpecFromHandle(Handle));
	}
	Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home);
	Scene.Tick(3);
	CheckBaseKit();
	UArenaHealthComponent* CurrentHealth = UArenaHealthComponent::FindHealthComponent(Scene.Player);
	if (!TestTrue(TEXT("The replacement owns the same ASC and fresh health"), OldHealth && CurrentHealth &&
		Scene.ASC->GetAvatarActor() == Scene.Player && CurrentHealth->GetHealth() > 0.0f && CurrentHealth->SelfDestructEffect))
	{
		return false;
	}
	OldHealth->DamageSelfDestruct(true);
	TestEqual(TEXT("Stale fall damage cannot hit the replacement"), CurrentHealth->GetHealth(), CurrentHealth->GetMaxHealth());

	int32 Settlements = 0;
	FGameplayMessageListenerHandle Listener = UGameplayMessageSubsystem::Get(Scene.World).RegisterListener<FArenaEliminationMessage>(
		TAG_Arena_Elimination_Settled, [&Scene, &Settlements](FGameplayTag, const FArenaEliminationMessage& Message)
		{
			if (Message.Victim == Scene.Player && Message.VictimState == Scene.PC->GetArenaPlayerState() &&
				Message.Killer == Scene.Opponent->GetArenaPlayerState())
			{
				++Settlements;
			}
		});
	UAbilitySystemComponent* Source = Scene.Enemy->GetAbilitySystemComponent();
	FGameplayEffectSpec Damage(GetDefault<UGameplayEffect>(CurrentHealth->SelfDestructEffect), Source->MakeEffectContext(), 1.0f);
	Source->ApplyGameplayEffectSpecToTarget(Damage, Scene.ASC);
	Source->ApplyGameplayEffectSpecToTarget(Damage, Scene.ASC);
	Listener.Unregister();
	TestEqual(TEXT("One credited elimination without either player's progression"), Settlements, 1);
	TestEqual(TEXT("The new pawn receives lethal damage"), CurrentHealth->GetHealth(), 0.0f);
	OldPawn->Destroy();
	Scene.PC->UnPossess();
	Scene.Player->Destroy();
	Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home);
	Scene.Tick(3);
	CheckBaseKit();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaHeldGrenadeTest, "Arena.Grenade.Cooldown.HeldRelease",
	ArenaProgressionCombat::Flags)

bool FArenaHeldGrenadeTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoProgression))
	{
		return false;
	}

	Scene.Player->GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Scene.ASC->RefreshAbilityActorInfo();
	Scene.Player->SetActorLocation(FVector(0, 0, 4500));
	Scene.Player->GetCharacterMovement()->SetMovementMode(MOVE_Flying);

	TArray<AActor*> Attachments;
	Scene.Player->GetAttachedActors(Attachments);
	auto FindHand = [&Attachments](FName Socket) -> UStaticMeshComponent*
	{
		for (AActor* Actor : Attachments)
		{
			if (Actor->GetAttachParentSocketName() == Socket)
			{
				return Actor->FindComponentByClass<UStaticMeshComponent>();
			}
		}
		return nullptr;
	};
	auto* Disc = FindHand(TEXT("Toss_l"));
	auto* Grenade = FindHand(TEXT("Toss_r"));
	if (!TestTrue(TEXT("Both hands are equipped before combat"), Disc && Grenade && !Disc->bHiddenInGame && !Grenade->bHiddenInGame))
	{
		return false;
	}

	Scene.Input(TEXT("InputTag.Grenade.Primary"));
	Scene.Tick(6);
	TestTrue(TEXT("The wind-up starts cooldown but keeps the disc in hand"), Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1) &&
		!Disc->bHiddenInGame && !TActorIterator<AArenaGrenadeBase>(Scene.World));
	for (int32 Frame = 0; Frame < 6 && !TActorIterator<AArenaGrenadeBase>(Scene.World); ++Frame)
	{
		TestFalse(TEXT("No early disappearance during the flick"), Disc->bHiddenInGame);
		Scene.Tick(1);
	}
	TestTrue(TEXT("The release frame launches the disc and empties only its hand"),
		TActorIterator<AArenaGrenadeBase>(Scene.World) && Disc->bHiddenInGame && !Grenade->bHiddenInGame);
	Scene.Tick(25);
	TestTrue(TEXT("Follow-through cannot restore the disc"), Disc->bHiddenInGame);

	const FGameplayTag Special = ArenaGameplayTags::InputTag_GrenadeSpecial;
	Scene.PC->Input_AbilityInputTagPressed(Special);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.Tick(14);
	TestTrue(TEXT("Cooking keeps the grenade visible while both slots cool down"),
		!Grenade->bHiddenInGame && Disc->bHiddenInGame && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));
	Scene.PC->Input_AbilityInputTagReleased(Special);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.Tick(3);
	TestFalse(TEXT("Release input alone does not hide the grenade"), Grenade->bHiddenInGame);
	Scene.Tick(14);
	TestTrue(TEXT("The grenade leaves on its own toss"), TActorIterator<AArenaTacticalGrenade>(Scene.World) &&
		Grenade->bHiddenInGame && Disc->bHiddenInGame);

	Scene.ASC->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(TAG_GrenadeSlot_1));
	TestTrue(TEXT("Early reload immediately restores only the disc"), !Disc->bHiddenInGame && Grenade->bHiddenInGame);
	Scene.Tick(2);
	if (FApp::CanEverRender())
	{
		const auto* Scan = Disc->GetOwner()->FindComponentByClass<UNiagaraComponent>();
		TestTrue(TEXT("Restoring the disc starts a scan attached to its mesh"),
			IsValid(Scan) && Scan->IsActive() && Scan->GetAttachParent() == Disc);
	}
	Scene.Tick(218);
	TestNull(TEXT("The disc scan cleans itself up"), Disc->GetOwner()->FindComponentByClass<UNiagaraComponent>());
	TestTrue(TEXT("Natural expiry restores the grenade"), !Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2) &&
		!Disc->bHiddenInGame && !Grenade->bHiddenInGame);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGrenadeCosmeticIsolationTest, "Arena.Progression.Combat.GrenadeCosmeticIsolation",
	ArenaProgressionCombat::Flags)

bool FArenaGrenadeCosmeticIsolationTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoProgression))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Gear = Scene.Player->FindComponentByClass<UArenaEquipmentManagerComponent>();
	if (!TestTrue(TEXT("Production starting items create two optional cosmetics"), Inventory && Gear &&
		Gear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass()).Num() == 2))
	{
		return false;
	}
	const auto Kit = Inventory->StartingLoadout;
	auto* Fragment = const_cast<UInventoryFragment_EquippableItem*>(Cast<UInventoryFragment_EquippableItem>(Kit.PrimaryItem.GetDefaultObject()
		->FindFragmentByClass(UInventoryFragment_EquippableItem::StaticClass())));
	if (!TestTrue(TEXT("Primary has a real cosmetic definition"), Fragment && Fragment->EquipmentDefinition))
	{
		return false;
	}
	Inventory->ClearInventory();
	const int32 CommonCount = Scene.ASC->GetActivatableAbilities().Num();
	auto* Cosmetic = Gear->EquipItem(Fragment->EquipmentDefinition);
	TestTrue(TEXT("An isolated WID spawns a visible actor without providing an ability"),
		Cosmetic && !Cosmetic->GetSpawnedActors().IsEmpty() && Scene.ASC->GetActivatableAbilities().Num() == CommonCount &&
		!Inventory->FindItemInSlot(TAG_LoadoutType_Grenade_PrimaryGrenade));
	Gear->UnequipAll();
	{
		TGuardValue<TSubclassOf<UArenaEquipmentDefinition>> Missing(Fragment->EquipmentDefinition, nullptr);
		TestTrue(TEXT("A missing WID is optional for a real item grant"), Inventory->TryGrantItem(Kit.PrimaryItem) &&
			UArenaShurikenItemInstance::Find(Scene.Player) && !Gear->GetFirstInstanceOfType<UArenaEquipmentInstance>());
		Inventory->ClearInventory();
	}
	{
		auto* Definition = Fragment->EquipmentDefinition.GetDefaultObject();
		TGuardValue<TArray<FArenaEquipmentActorToSpawn>> MissingActor(Definition->ActorsToSpawn, TArray<FArenaEquipmentActorToSpawn>{FArenaEquipmentActorToSpawn()});
		auto* Item = Inventory->TryGrantItem(Kit.PrimaryItem);
		auto* Empty = Gear->GetFirstInstanceOfType<UArenaEquipmentInstance>();
		TestTrue(TEXT("A missing actor class cannot roll back an inventory grant"), Item && Empty && Empty->GetSpawnedActors().IsEmpty() &&
			Inventory->IsGrantedItem(Item, TAG_LoadoutType_Grenade_PrimaryGrenade));
		Inventory->ClearInventory();
	}
	Scene.PC->UnPossess();
	Gear->DestroyComponent();
	Scene.PC->Possess(Scene.Player);
	Scene.Tick(3);
	auto* Primary = UArenaShurikenItemInstance::Find(Scene.Player);
	auto* Secondary = UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player);
	if (!TestTrue(TEXT("Possession without any equipment manager grants both real input slots"),
		!Scene.Player->FindComponentByClass<UArenaEquipmentManagerComponent>() && Primary && Secondary &&
		Inventory->FindItemForCooldownSlot(TAG_GrenadeSlot_1) == Primary &&
		Inventory->FindItemForCooldownSlot(TAG_GrenadeSlot_2) == Secondary->GetAssociatedItem() &&
		Scene.ASC->GetActivatableAbilities().Num() == CommonCount + 2))
	{
		return false;
	}

	const auto* Recall = LoadObject<UArenaGrenadeDefinitionData>(nullptr, TEXT("/Game/Blueprints/Weapon/Progression/DA_TDM_Recall3.DA_TDM_Recall3"));
	TestTrue(TEXT("Update primary configuration without gear"), Primary->SetCurrentGrenadeDef(Recall));
	Scene.Player->GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Scene.ASC->RefreshAbilityActorInfo();
	Scene.Input(TEXT("InputTag.Grenade.Primary"));
	Scene.Tick(35);
	auto* Blade = Primary->GetActiveShuriken();
	TestTrue(TEXT("Actual left input throws a tracked blade without gear"),
		IsValid(Blade) && Primary->GetCommand().Action == EArenaBladeAction::Recall && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1));
	const FGameplayTag Special = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special"));
	Scene.PC->Input_AbilityInputTagPressed(Special);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.Tick(3);
	TestTrue(TEXT("Right input begins cooking while the primary is cooling without gear"),
		Secondary->IsActive() && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));
	Inventory->ClearInventory();
	TestTrue(TEXT("Removal during flight and cooking destroys the tracked blade and revokes both grants"),
		!IsValid(Blade) && !Primary->GetActiveShuriken() && !UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player) &&
		Scene.ASC->GetActivatableAbilities().Num() == CommonCount);
	Scene.Tick(190);
	TestFalse(TEXT("A revoked cook cannot spawn a delayed grenade"), bool(TActorIterator<AArenaTacticalGrenade>(Scene.World)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaMissingCosmeticsTest, "Arena.Progression.Combat.MissingCosmetics",
	ArenaProgressionCombat::Flags)

bool FArenaMissingCosmeticsTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoProgression))
	{
		return false;
	}
	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Gear = Scene.Player->FindComponentByClass<UArenaEquipmentManagerComponent>();
	if (!TestTrue(TEXT("Both production components exist"), Inventory && Gear))
	{
		return false;
	}
	const auto Kit = Inventory->StartingLoadout;
	auto GetCosmetic = [](TSubclassOf<UArenaInventoryItemDefinition> Type)
	{
		const auto* Definition = Type.GetDefaultObject();
		return Definition ? const_cast<UInventoryFragment_EquippableItem*>(Cast<UInventoryFragment_EquippableItem>(
			Definition->FindFragmentByClass(UInventoryFragment_EquippableItem::StaticClass()))) : nullptr;
	};
	auto* Right = GetCosmetic(Kit.PrimaryItem);
	auto* Left = GetCosmetic(Kit.SecondaryItem);
	if (!TestTrue(TEXT("Both default items have cosmetic fragments"), Right && Right->EquipmentDefinition && Left && Left->EquipmentDefinition))
	{
		return false;
	}
	Inventory->ClearInventory();
	TGuardValue<TSubclassOf<UArenaEquipmentDefinition>> MissingRight(Right->EquipmentDefinition, nullptr);
	TGuardValue<TArray<FArenaEquipmentActorToSpawn>> MissingLeftActor(Left->EquipmentDefinition.GetDefaultObject()->ActorsToSpawn,
		TArray<FArenaEquipmentActorToSpawn>{FArenaEquipmentActorToSpawn()});
	const int32 Common = Scene.ASC->GetActivatableAbilities().Num();
	auto* Blade = Cast<UArenaShurikenItemInstance>(Inventory->TryGrantItem(Kit.PrimaryItem));
	auto* Tactical = Cast<UArenaTacticalGrenadeItemInstance>(Inventory->TryGrantItem(Kit.SecondaryItem));
	auto* Empty = Gear->GetFirstInstanceOfType<UArenaEquipmentInstance>();
	const auto* Recall = LoadObject<UArenaGrenadeDefinitionData>(nullptr, TEXT("/Game/Blueprints/Weapon/Progression/DA_TDM_Recall3.DA_TDM_Recall3"));
	const auto* Air = LoadObject<UArenaGrenadeDefinitionData>(nullptr, TEXT("/Game/Blueprints/Weapon/Progression/DA_TDM_Air2.DA_TDM_Air2"));
	if (!TestTrue(TEXT("Missing primary WID and secondary actor allow all four grants"),
		Blade && Tactical && Empty && Empty->GetSpawnedActors().IsEmpty() && Blade->SetCurrentGrenadeDef(Recall) && Tactical->SetCurrentGrenadeDef(Air) &&
		Inventory->TryGrantItem(LoadClass<UArenaInventoryItemDefinition>(nullptr,
			TEXT("/Game/Blueprints/Weapon/AbilityItem/Movement/ID_AbilityItem_Dash.ID_AbilityItem_Dash_C"))) &&
		Inventory->TryGrantItem(LoadClass<UArenaInventoryItemDefinition>(nullptr,
			TEXT("/Game/Blueprints/Weapon/AbilityItem/Deployment/ID_AbilityItem_DeployShield.ID_AbilityItem_DeployShield_C"))) &&
		Inventory->GetAllItems().Num() == 4 && Scene.ASC->GetActivatableAbilities().Num() == Common + 4))
	{
		return false;
	}

	Scene.Player->GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Scene.ASC->RefreshAbilityActorInfo();
	Scene.Player->SetActorLocation(FVector(0, 0, 4500));
	Scene.Player->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	const FName Primary(TEXT("InputTag.Grenade.Primary"));
	Scene.Input(Primary);
	Scene.Tick(28);
	TestTrue(TEXT("A blade leaves the hand without a WID"), Blade->GetActiveShuriken() && Blade->GetCommand().Action == EArenaBladeAction::Recall);
	Scene.Input(Primary);
	AArenaReturningShuriken* Returning = Blade->GetActiveShuriken();
	if (!TestTrue(TEXT("The second press starts a return without a cosmetic"),
		IsValid(Returning) && Returning->IsReturning() && Blade->GetCommand().Action == EArenaBladeAction::Wait))
	{
		return false;
	}
	const double StartDistance = FVector::Dist(Returning->GetActorLocation(), Scene.Player->GetActorLocation());
	Scene.Tick(30);
	const double RemainingDistance = IsValid(Returning) ? FVector::Dist(Returning->GetActorLocation(), Scene.Player->GetActorLocation()) : 0.0;
	// A far blade can still be outside its catch radius after 0.6 seconds. Wait for the actual catch.
	int32 Frames = 30;
	while (IsValid(Returning) && Returning->IsReturning() && Frames < 50)
	{
		Scene.Tick(1);
		++Frames;
	}
	AddInfo(FString::Printf(TEXT("Recall from %.1f cm, %.1f cm left at 0.60 s, resolved after %.2f s"),
		StartDistance, RemainingDistance, Frames * 0.02f));
	TestTrue(TEXT("The blade was caught during the original cooldown"),
		Blade->GetCommand().Action == EArenaBladeAction::Bonus && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1));
	Scene.Input(Primary);
	int32 BonusCount = 0;
	for (TActorIterator<AArenaGrenadeBase> It(Scene.World); It; ++It)
	{
		++BonusCount;
	}
	TestTrue(TEXT("Exactly one bonus shot consumes the catch"), Blade->GetCommand().Action == EArenaBladeAction::Throw &&
		BonusCount == 1 && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1));

	const FGameplayTag Secondary = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special"));
	Scene.PC->Input_AbilityInputTagPressed(Secondary);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.Tick(12);
	Scene.PC->Input_AbilityInputTagReleased(Secondary);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.Tick(30);
	AArenaTacticalGrenade* Shot = Tactical->GetCommand().Target.Get();
	if (!TestTrue(TEXT("The tactical projectile is live despite the absent cosmetic actor"), IsValid(Shot)))
	{
		return false;
	}
	Scene.Input(Secondary.GetTagName());
	TestTrue(TEXT("The tactical projectile can still suspend"), Shot->IsSuspended());
	Gear->UnequipAll();
	Scene.Input(Secondary.GetTagName());
	TestTrue(TEXT("Removing only the empty equipment preserves detonation and both cooldowns"),
		!IsValid(Shot) && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1) && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));

	Scene.Player->SetActorLocation(Scene.Home);
	Scene.Input(TEXT("InputTag.Mobility"));
	Scene.Tick(18);
	TestTrue(TEXT("Shift moves and cools with no cosmetics"), FVector::Dist2D(Scene.Home, Scene.Player->GetActorLocation()) > 100.0 &&
		Scene.ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Dash"))));
	TestNotNull(TEXT("Q deploys without cosmetics"), Scene.Deploy(*this));
	Inventory->ClearInventory();
	TestTrue(TEXT("A clear revokes all four abilities"), Scene.ASC->GetActivatableAbilities().Num() == Common && Inventory->GetAllItems().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaFourSlotsAfterRemovalTest, "Arena.Progression.Combat.FourSlotsAfterRemoval",
	ArenaProgressionCombat::Flags)

bool FArenaFourSlotsAfterRemovalTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Dash"), TEXT("Shield")}))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Gear = Scene.Player->FindComponentByClass<UArenaEquipmentManagerComponent>();
	const auto Items = Inventory->GetAllItems();
	TArray<FGameplayAbilitySpecHandle> Grants;
	for (const FGameplayAbilitySpec& Spec : Scene.ASC->GetActivatableAbilities())
	{
		if (Items.Contains(Cast<UArenaInventoryItemInstance>(Spec.SourceObject.Get())))
		{
			Grants.Add(Spec.Handle);
		}
	}
	if (!TestEqual(TEXT("Four distinct item grants"), Grants.Num(), 4) || !TestNotNull(TEXT("Cosmetic manager"), Gear))
	{
		return false;
	}

	Scene.LeaveChamber();
	Gear->DestroyComponent();
	Scene.Shop->DestroyComponent();
	Scene.Shop = nullptr;
	TestTrue(TEXT("Both optional components are absent and items are unchanged"),
		!Scene.PC->GetArenaPlayerState()->FindComponentByClass<UArenaProgressionComponent>() &&
		!Scene.Player->FindComponentByClass<UArenaEquipmentManagerComponent>() && Inventory->GetAllItems() == Items);
	const FVector Origin = Scene.Player->GetActorLocation();
	Scene.Input(TEXT("InputTag.Mobility"));
	Scene.Tick(24);
	TestTrue(TEXT("Dash still moves the player"), FVector::Dist2D(Scene.Player->GetActorLocation(), Origin) > 100.0);
	TestNotNull(TEXT("The deployment grant still creates a shield"), Scene.Deploy(*this));
	Scene.Tick(10);
	Scene.Player->GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Scene.ASC->RefreshAbilityActorInfo();
	Scene.Input(TEXT("InputTag.Grenade.Primary"));
	Scene.Tick(35);
	TestTrue(TEXT("Primary throw commits its cooldown"), Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1));
	Scene.PC->Input_AbilityInputTagPressed(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special")));
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.Tick(3);
	TestTrue(TEXT("Secondary throw commits its own cooldown"), Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));
	Inventory->ClearInventory();
	for (const auto Handle : Grants)
	{
		TestNull(TEXT("Clearing inventory revokes each grant without either component"), Scene.ASC->FindAbilitySpecFromHandle(Handle));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaInventoryAuthorityTest, "Arena.Progression.Combat.InventoryAuthority",
	ArenaProgressionCombat::Flags)

bool FArenaInventoryAuthorityTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Dash")}))
	{
		return false;
	}
	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Dash = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
	const auto* Spec = Scene.ASC->GetActivatableAbilities().FindByPredicate([Dash](const FGameplayAbilitySpec& Entry)
	{
		return Entry.SourceObject.Get() == Dash;
	});
	if (!TestTrue(TEXT("Dash starts without a return window"), Dash && Spec && Dash->GetSkillSettings<FArenaMobilitySettings>() &&
		Dash->GetSkillSettings<FArenaMobilitySettings>()->ReturnWindowSeconds == 0.0f))
	{
		return false;
	}
	const auto DashHandle = Spec->Handle;
	const uint32 Version = Dash->GetConfigurationRevision();
	auto& Owned = const_cast<FArenaProgressionSnapshot&>(Scene.Shop->GetSnapshot()).Owned;
	const auto Original = Owned;
	auto TryDash = [&](bool bShouldReturn)
	{
		const FVector Before = Scene.Player->GetActorLocation();
		Scene.Input(TEXT("InputTag.Mobility"));
		Scene.Tick(16);
		TestTrue(TEXT("The item moves the character"), FVector::Dist2D(Before, Scene.Player->GetActorLocation()) > 100.0);
		TestEqual(TEXT("Return window follows the item alone"), UArenaGameplayAbility_Dash::CanReturnFromDash(Scene.Player), bShouldReturn);
		Scene.Input(TEXT("InputTag.Mobility"));
		Scene.Tick(3);
		TestEqual(TEXT("Actual second press respects the configured window"),
			FVector::Dist2D(Before, Scene.Player->GetActorLocation()) < 10.0, bShouldReturn);
		Scene.Tick(320);
	};
	TryDash(false);
	Owned.Add(TEXT("Return"));
	Owned.Add(TEXT("Shield"));
	TryDash(false);
	TestTrue(TEXT("Records alone cannot fill an empty slot or update the dash source"),
		!Inventory->FindGrantedItem(TAG_LoadoutType_Ability_DeploymentAbility) && Dash->GetConfigurationRevision() == Version);
	Owned = Original;
	FArenaMobilitySettings Settings = *Dash->GetSkillSettings<FArenaMobilitySettings>();
	Settings.ReturnWindowSeconds = 1.5f;
	TestTrue(TEXT("Backpack edit preserves the original grant"), Dash->SetSkillSettings(Settings) && Scene.ASC->FindAbilitySpecFromHandle(DashHandle) &&
		Scene.ASC->FindAbilitySpecFromHandle(DashHandle)->SourceObject.Get() == Dash && Owned == Original);
	TryDash(true);
	Owned.Add(TEXT("Return"));
	TryDash(true);
	Owned = Original;
	TryDash(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaItemEffectsIgnoreOwnedTest, "Arena.Progression.Combat.ItemEffectsIgnoreOwned",
	ArenaProgressionCombat::Flags)

bool FArenaItemEffectsIgnoreOwnedTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto& Owned = const_cast<FArenaProgressionSnapshot&>(Scene.Shop->GetSnapshot()).Owned;
	Owned = {TEXT("Dash"), TEXT("Shield")};
	const int32 SpecCount = Scene.ASC->GetActivatableAbilities().Num();
	Scene.Input(TEXT("InputTag.Mobility"));
	Scene.Input(TEXT("InputTag.Deploy"));
	Scene.Tick(15);
	TestTrue(TEXT("Records cannot activate either empty skill slot"),
		!Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) &&
		!Inventory->FindGrantedItem(TAG_LoadoutType_Ability_DeploymentAbility) && Scene.ASC->GetActivatableAbilities().Num() == SpecCount &&
		!Scene.ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Dash"))) &&
		!Scene.ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Deploy"))) &&
		FVector::Dist2D(Scene.Home, Scene.Player->GetActorLocation()) < 5.0);
	Owned.Reset();
	if (!Scene.Buy(*this, {TEXT("Dash"), TEXT("Shield")}))
	{
		return false;
	}

	const auto Purchased = Scene.Shop->GetSnapshot();
	const auto Items = Inventory->GetAllItems();
	auto* Primary = UArenaShurikenItemInstance::Find(Scene.Player);
	auto* Secondary = UArenaTacticalGrenadeItemInstance::Find(Scene.Player);
	auto* Shield = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_DeploymentAbility);
	const auto* Blade = Scene.Shop->Resolve(S::Primary, {TEXT("Recall1"), TEXT("Recall2"), TEXT("Recall3")}).Grenade;
	const auto* Air = Scene.Shop->Resolve(S::Secondary, {TEXT("Air1"), TEXT("Air2")}).Grenade;
	TArray<FGameplayAbilitySpecHandle> Grants;
	for (const FGameplayAbilitySpec& Spec : Scene.ASC->GetActivatableAbilities())
	{
		if (Items.Contains(Cast<UArenaInventoryItemInstance>(Spec.SourceObject.Get())))
		{
			Grants.Add(Spec.Handle);
		}
	}
	if (!TestTrue(TEXT("Four live grants and two independent grenade variants"), Grants.Num() == 4 && Primary && Secondary && Shield && Blade && Air))
	{
		return false;
	}

	Scene.LeaveChamber();
	Scene.Player->GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Scene.ASC->RefreshAbilityActorInfo();
	auto CastItems = [&](bool bUpgraded)
	{
		Scene.Player->SetActorLocation(FVector(0, 0, 4500));
		Scene.Player->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		Scene.PC->SetControlRotation(FRotator(15, 0, 0));
		Scene.Input(TEXT("InputTag.Grenade.Primary"));
		Scene.Tick(28);
		TActorIterator<AArenaGrenadeBase> First(Scene.World);
		if (!TestTrue(TEXT("Actual primary projectile and command use the current item"),
			First && First->GetGrenadeDefinitionData() == Primary->GetCurrentGrenadeDef() &&
			(First->GetGrenadeDefinitionData() == Blade) == bUpgraded &&
			(Primary->GetCommand().Action == EArenaBladeAction::Recall) == bUpgraded && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1)))
		{
			return false;
		}
		First->Destroy();

		const FGameplayTag Special = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special"));
		Scene.PC->Input_AbilityInputTagPressed(Special);
		Scene.ASC->ProcessAbilityInput(0.02f, false);
		Scene.Tick(12);
		Scene.PC->Input_AbilityInputTagReleased(Special);
		Scene.ASC->ProcessAbilityInput(0.02f, false);
		Scene.Tick(30);
		TActorIterator<AArenaTacticalGrenade> Second(Scene.World);
		if (!TestTrue(TEXT("Actual secondary projectile and command use the current item"),
			Second && Second->GetGrenadeDefinitionData() == Secondary->GetCurrentGrenadeDef() &&
			(Second->GetGrenadeDefinitionData() == Air) == bUpgraded &&
			(Secondary->GetCommand().Action == EArenaTacticalAction::Suspend) == bUpgraded && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2)))
		{
			return false;
		}
		Second->Destroy();

		Scene.Player->SetActorLocation(FVector(0, 0, 98));
		auto* Behavior = Scene.Deploy(*this);
		if (!Behavior)
		{
			return false;
		}
		AActor* Dome = Behavior->GetOwner();
		const FVector Center = Dome->GetActorLocation();
		Scene.Player->SetActorLocation(FVector(0, -700, 98));
		Scene.Tick(16);
		TestTrue(TEXT("Shield follow is controlled by the deployment item"),
			FVector::Dist2D(Dome->GetActorLocation(), bUpgraded ? Scene.Player->GetActorLocation() : Center) < 5.0);
		Scene.Tick(510);
		return TestTrue(TEXT("Every cast keeps the same four items and handles"),
			Inventory->GetAllItems() == Items && !Grants.ContainsByPredicate([&](FGameplayAbilitySpecHandle Handle)
			{
				const auto* Spec = Scene.ASC->FindAbilitySpecFromHandle(Handle);
				return !Spec || !Items.Contains(Cast<UArenaInventoryItemInstance>(Spec->SourceObject.Get()));
			}));
	};

	Owned.Append({TEXT("Recall1"), TEXT("Recall2"), TEXT("Recall3"), TEXT("Air1"), TEXT("Air2"), TEXT("Follow")});
	if (!CastItems(false))
	{
		return false;
	}
	Owned = Purchased.Owned;
	if (!CastItems(false))
	{
		return false;
	}
	FArenaDeploymentSettings Settings;
	Settings.bFollowCaster = true;
	if (!TestTrue(TEXT("Only inventory settings change while the purchase record and balance stay fixed"),
		Shield->SetSkillSettings(Settings) && Primary->SetCurrentGrenadeDef(Blade) && Secondary->SetCurrentGrenadeDef(Air) &&
		Scene.Shop->GetSnapshot().Balance == Purchased.Balance && Scene.Shop->GetSnapshot().Revision == Purchased.Revision && Owned == Purchased.Owned) ||
		!CastItems(true))
	{
		return false;
	}
	Owned.Reset();
	return CastItems(true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaCookCancellationTest, "Arena.Progression.Combat.CookCancellation", ArenaProgressionCombat::Flags)

bool FArenaCookCancellationTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	TGuardValue<uint64> RestoreFrame(GFrameCounter, GFrameCounter);
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}
	auto* Item = UArenaTacticalGrenadeItemInstance::Find(Scene.Player);
	auto* Ability = UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player);
	if (!TestTrue(TEXT("The secondary item grants the ADS ability"), Item && Ability && Item->GetCurrentGrenadeDef()))
	{
		return false;
	}
	auto* ShortCooldown = DuplicateObject<UArenaGrenadeDefinitionData>(Item->GetCurrentGrenadeDef(), Scene.Tree);
	ShortCooldown->GrenadeAbilityCooldownTime = 0.12f;
	ShortCooldown->TimeBeforeExplosion = 3.5f;
	if (!TestTrue(TEXT("This item can cook again before the first fuse expires"), Item->SetCurrentGrenadeDef(ShortCooldown)))
	{
		return false;
	}
	Scene.Player->GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Scene.ASC->RefreshAbilityActorInfo();
	Scene.Player->SetActorLocation(FVector(0, 0, 4500));
	Scene.Player->GetCharacterMovement()->SetMovementMode(MOVE_Flying);

	int32 Exceptions = 0;
	const FDelegateHandle Listener = FBlueprintCoreDelegates::OnScriptException.AddLambda(
		[Ability, &Exceptions](const UObject* Object, const FFrame&, const FBlueprintExceptionInfo& Info)
		{
			if (Object == Ability && Info.GetType() == EBlueprintExceptionType::AccessViolation)
			{
				++Exceptions;
			}
		});
	ON_SCOPE_EXIT
	{
		FBlueprintCoreDelegates::OnScriptException.Remove(Listener);
	};

	const auto IsCooking = [Ability]()
	{
		return UKismetSystemLibrary::K2_IsTimerActive(Ability, TEXT("TimeoutDetonate"));
	};
	const auto Press = [&]()
	{
		Scene.PC->Input_AbilityInputTagPressed(ArenaGameplayTags::InputTag_GrenadeSpecial);
		Scene.ASC->ProcessAbilityInput(0.02f, false);
		Scene.Tick(40);
		return TestTrue(TEXT("ADS is active with an in-hand fuse"), Ability->IsActive() && IsCooking());
	};
	const auto Cancel = [&]()
	{
		Scene.ASC->CancelAbilityHandle(Ability->GetCurrentAbilitySpecHandle());
		Scene.PC->Input_AbilityInputTagReleased(ArenaGameplayTags::InputTag_GrenadeSpecial);
		Scene.ASC->ProcessAbilityInput(0.02f, false);
		TestFalse(TEXT("Cancellation ends ADS and clears its own timer"), Ability->IsActive() || IsCooking());
	};
	if (!Press())
	{
		return false;
	}
	{
		// Exercise the ability's own cleanup independently of GAS's optional blanket timer cleanup.
		IConsoleVariable* AutoClear = IConsoleManager::Get().FindConsoleVariable(TEXT("AbilitySystem.ClearAbilityTimers"));
		if (!TestNotNull(TEXT("GAS timer cleanup setting"), AutoClear))
		{
			return false;
		}
		const int32 Previous = AutoClear->GetInt();
		ON_SCOPE_EXIT
		{
			AutoClear->SetWithCurrentPriority(Previous);
		};
		AutoClear->SetWithCurrentPriority(0);
		TestEqual(TEXT("Only the ability can clear this timer"), AutoClear->GetInt(), 0);
		Cancel();
	}
	Scene.Tick(200);
	TestFalse(TEXT("A cancelled fuse cannot throw a grenade"), bool(TActorIterator<AArenaTacticalGrenade>(Scene.World)));
	if (!Press())
	{
		return false;
	}
	Cancel();
	if (!Press())
	{
		return false;
	}
	Scene.Tick(110);
	TestTrue(TEXT("The next cook survives the previous fuse deadline"), Ability->IsActive() && IsCooking());
	Cancel();
	Scene.Tick(200);
	TestFalse(TEXT("No cancelled cast spawns a delayed grenade"), bool(TActorIterator<AArenaTacticalGrenade>(Scene.World)));
	TestEqual(TEXT("Cancellation cannot call into an expired ADS graph"), Exceptions, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaCookAndReplaceTest, "Arena.Progression.Combat.CookAndReplace",
	ArenaProgressionCombat::Flags)

bool FArenaCookAndReplaceTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Air1"), TEXT("Air2")}))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Item = UArenaTacticalGrenadeItemInstance::Find(Scene.Player);
	auto* Ability = UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player);
	const auto* Base = Scene.Shop->Resolve(S::Secondary, {}).Grenade;
	if (!TestTrue(TEXT("The purchased grenade has its own upgraded definition"), Ability && Item && Base && Item->GetCurrentGrenadeDef() != Base))
	{
		return false;
	}

	const auto* Air = Item->GetCurrentGrenadeDef();
	const auto Before = Scene.Shop->GetSnapshot();
	const auto OldHandle = Ability->GetCurrentAbilitySpecHandle();
	const FGameplayTag Input = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special"));
	Scene.Player->GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Scene.ASC->RefreshAbilityActorInfo();
	Scene.Player->SetActorLocation(FVector(0, 0, 4500));
	Scene.Player->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	const auto Access = Scene.ApplyTrainingEffect();
	Scene.PC->Input_AbilityInputTagPressed(Input);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.Tick(12);
	if (!TestTrue(TEXT("The throw is cooking with valid training access"), Ability->IsActive() && Scene.Shop->HasTrainingAccess()))
	{
		return false;
	}
	Scene.Shop->RequestPurchase(TEXT("Air3"));
	TestFalse(TEXT("Training cannot refund an active throw"), Scene.Shop->RefundTrainingBuild());
	TestTrue(TEXT("A blocked upgrade leaves the wallet, build and item unchanged"),
		Scene.Shop->GetSnapshot().Owned == Before.Owned && Scene.Shop->GetSnapshot().Balance == Before.Balance &&
		Scene.Shop->GetSnapshot().Revision == Before.Revision && Item->GetCurrentGrenadeDef() == Air);
	TestTrue(TEXT("Inventory can change the next throw during the cook"), Item->SetCurrentGrenadeDef(Base));
	Scene.PC->Input_AbilityInputTagReleased(Input);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.Tick(30);
	AArenaTacticalGrenade* Shot = Item->GetCommand().Target.Get();
	if (!TestTrue(TEXT("The released grenade still uses the definition captured when cooking began"),
		IsValid(Shot) && Shot->GetGrenadeDefinitionData() == Air && Item->GetCurrentGrenadeDef() == Base &&
		Item->GetCommand().Action == EArenaTacticalAction::Suspend))
	{
		return false;
	}

	Scene.PC->Input_AbilityInputTagPressed(Input);
	TestTrue(TEXT("The inventory advances the revision before input dispatch"), Item->SetCurrentGrenadeDef(Air));
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.PC->Input_AbilityInputTagReleased(Input);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	TestFalse(TEXT("A buffered suspend cannot cross a configuration change"), Shot->IsSuspended());
	Scene.Input(Input.GetTagName());
	FGameplayEventData OldDetonation;
	if (!TestTrue(TEXT("The current action suspends and captures an exact detonation command"),
		Shot->IsSuspended() && Item->GetCommand().Action == EArenaTacticalAction::Detonate &&
		Ability->BuildInputEvent(*Ability->GetCurrentAbilitySpec(), OldDetonation)))
	{
		return false;
	}

	Scene.PC->Input_AbilityInputTagPressed(Input);
	Inventory->RemoveItemInstance(Item);
	auto* Replacement = Inventory->TryGrantItem(Item->GetItemDef(), TAG_LoadoutType_Grenade_SecondaryGrenade);
	auto* NewAbility = UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player);
	if (!TestTrue(TEXT("Replacement gets a fresh grant with no control over the old projectile"),
		Replacement && Replacement != Item && Replacement->SetCurrentGrenadeDef(Air) && NewAbility &&
		NewAbility->GetCurrentAbilitySpecHandle() != OldHandle && !Scene.ASC->FindAbilitySpecFromHandle(OldHandle) &&
		NewAbility->GetTacticalCommand().Action == EArenaTacticalAction::Throw))
	{
		return false;
	}
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	Scene.PC->Input_AbilityInputTagReleased(Input);
	Scene.ASC->ProcessAbilityInput(0.02f, false);
	TestFalse(TEXT("The old detonation fails on the replacement grant"),
		NewAbility->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &OldDetonation));
	NewAbility->HandleInputCommand(OldDetonation);
	Scene.Input(Input.GetTagName());
	Scene.Tick(4);
	TestTrue(TEXT("Old and new inputs preserve the original fuse and the slot cooldown"),
		IsValid(Shot) && Shot->IsSuspended() && !NewAbility->IsActive() && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));
	Scene.Tick(150);
	TestTrue(TEXT("The uncontrolled projectile times out once without a second throw"),
		!IsValid(Shot) && !TActorIterator<AArenaTacticalGrenade>(Scene.World) && Scene.ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));
	Scene.ASC->RemoveActiveGameplayEffect(Access);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSkillRegrantInputTest, "Arena.Progression.Combat.SkillRegrantInput",
	ArenaProgressionCombat::Flags)

bool FArenaSkillRegrantInputTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	const TArray<FName> Purchases = {TEXT("Dash"), TEXT("Return"), TEXT("Shield"), TEXT("Follow")};
	if (!Scene.Start(*this) || !Scene.ApplyTrainingEffect().IsValid() || !Scene.Buy(*this, Purchases))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto FindSpec = [&Scene](const UArenaInventoryItemInstance* Item)
	{
		return Scene.ASC->GetActivatableAbilities().FindByPredicate([Item](const FGameplayAbilitySpec& Spec)
		{
			return Item && Spec.SourceObject.Get() == Item;
		});
	};
	struct FOriginalPress
	{
		FGameplayTag Slot;
		FGameplayAbilitySpecHandle Handle;
		FGameplayEventData Payload;
		UArenaInventoryItemInstance* Item = nullptr;
	};
	TArray<FOriginalPress> Presses;
	for (EArenaTalentSlot Slot : {S::Mobility, S::Deployment})
	{
		FOriginalPress& Press = Presses.AddDefaulted_GetRef();
		Press.Slot = UArenaProgressionDefinition::GetSlotTag(Slot);
		Press.Item = Inventory->FindGrantedItem(Press.Slot);
		const FGameplayAbilitySpec* Spec = FindSpec(Press.Item);
		const auto* Ability = Spec ? Cast<UArenaGameplayAbility_FromSkillItem>(Spec->GetPrimaryInstance()) : nullptr;
		if (!TestTrue(TEXT("The purchased skill accepts its current input"), Ability &&
			Ability->BuildInputEvent(*Spec, Press.Payload) && Ability->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &Press.Payload)))
		{
			return false;
		}
		Press.Handle = Spec->Handle;
	}

	if (!TestTrue(TEXT("Training refund removes both skill grants"), Scene.Shop->RefundTrainingBuild() &&
		Scene.Shop->GetSnapshot().Balance == 35 && Inventory->GetAllItems().Num() == 2) || !Scene.Buy(*this, Purchases))
	{
		return false;
	}
	for (const FOriginalPress& Press : Presses)
	{
		const auto* Item = Inventory->FindGrantedItem(Press.Slot);
		const FGameplayAbilitySpec* Spec = FindSpec(Item);
		const auto* Ability = Spec ? Cast<UArenaGameplayAbility_FromSkillItem>(Spec->GetPrimaryInstance()) : nullptr;
		FGameplayEventData Current;
		if (!TestTrue(TEXT("A replacement has a fresh handle and source but the same avatar, slot and revision"),
			Ability && Item != Press.Item && Item->GetConfigurationRevision() == Press.Item->GetConfigurationRevision() &&
			Spec->Handle != Press.Handle && !Scene.ASC->FindAbilitySpecFromHandle(Press.Handle) &&
			Ability->BuildInputEvent(*Spec, Current) && Current.Instigator == Press.Payload.Instigator && Current.EventTag == Press.Payload.EventTag))
		{
			return false;
		}
		const FString Label = Press.Slot.ToString();
		const FGameplayAbilitySpecHandle Handle = Spec->Handle;
		FGameplayEventData Missing = Current;
		Missing.OptionalObject2 = nullptr;
		TestFalse(Label + TEXT(" rejects a missing source"), Ability->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &Missing));
		TestFalse(Label + TEXT(" refuses the previous item's event on the replacement spec"),
			Scene.ASC->TriggerAbilityFromGameplayEvent(Handle, Scene.ASC->AbilityActorInfo.Get(), Press.Payload.EventTag, &Press.Payload, *Scene.ASC));
		TestTrue(Label + TEXT(" still accepts a new press"), Ability->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &Current));
	}
	TestFalse(TEXT("Stale input never consumes either cooldown"), Scene.ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Dash"))) ||
		Scene.ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Deploy"))));
	Scene.Input(TEXT("InputTag.Mobility"));
	Scene.Tick(16);
	TestTrue(TEXT("Fresh Shift opens the purchased return window"), UArenaGameplayAbility_Dash::CanReturnFromDash(Scene.Player));
	Scene.Input(TEXT("InputTag.Mobility"));
	TestNotNull(TEXT("Fresh Q deploys the purchased shield"), Scene.Deploy(*this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaReleaseDuringLoadoutTest, "Arena.Progression.Combat.ReleaseDuringLoadout",
	ArenaProgressionCombat::Flags)

bool FArenaReleaseDuringLoadoutTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	const auto* Dash = Scene.Tree->FindNode(TEXT("Dash"));
	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	if (!TestTrue(TEXT("The production controller has its starting grants"), Dash && Inventory && Inventory->GetAllItems().Num() == 2))
	{
		return false;
	}

	Scene.Shop->DestroyComponent();
	Scene.Shop = nullptr;
	const FGameplayTag Channel = FGameplayTag::RequestGameplayTag(TEXT("Arena.Inventory.Message.StackChanged"));
	for (const bool bOnGrant : {true, false})
	{
		UArenaInventoryItemInstance* Item = bOnGrant ? nullptr : Inventory->TryGrantItem(Dash->Item);
		bool bReleased = false;
		FGameplayMessageListenerHandle Listener = UGameplayMessageSubsystem::Get(Scene.World).RegisterListener<FArenaInventoryChangeMessage>(
			Channel, [&](FGameplayTag, const FArenaInventoryChangeMessage& Message)
			{
				if (!bReleased && Message.InventoryOwner == Inventory && Message.Instance &&
					Message.Instance->GetItemDef() == Dash->Item && (Message.Delta > 0) == bOnGrant)
				{
					bReleased = true;
					Scene.PC->UnPossess();
				}
			});
		if (bOnGrant)
		{
			Inventory->TryGrantItem(Dash->Item);
		}
		else
		{
			Inventory->RemoveItemInstance(Item);
		}
		Listener.Unregister();
		TestTrue(TEXT("An inventory notification released the old pawn"), bReleased && !Scene.PC->GetPawn());
		TestTrue(TEXT("A release during a loadout change still empties the inventory"), Inventory->GetAllItems().IsEmpty());
		for (const FGameplayAbilitySpec& Spec : Scene.ASC->GetActivatableAbilities())
		{
			TestNull(TEXT("No item spec survives the release"), Cast<UArenaInventoryItemInstance>(Spec.SourceObject.Get()));
		}
		Scene.Player->Destroy();
		Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home);
		Scene.Tick(2);
		if (!TestTrue(TEXT("Each new pawn receives exactly its two fresh starting grants"),
			Inventory->GetAllItems().Num() == 2 && UArenaShurikenItemInstance::Find(Scene.Player) &&
			UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player) && Inventory->CanAddItemDefinition(Dash->Item, 1)))
		{
			return false;
		}
	}

	// A clear issued by a listener must also win if possession is retained.
	FGameplayMessageListenerHandle Clear = UGameplayMessageSubsystem::Get(Scene.World).RegisterListener<FArenaInventoryChangeMessage>(
		Channel, [Inventory](FGameplayTag, const FArenaInventoryChangeMessage& Message)
		{
			if (Message.InventoryOwner == Inventory && Message.Delta > 0)
			{
				Inventory->ClearInventory();
			}
		});
	auto* Interrupted = Inventory->TryGrantItem(Dash->Item);
	Clear.Unregister();
	TestTrue(TEXT("A clear during grant revokes the entire inventory and returns no retired source"),
		!Interrupted && Inventory->GetAllItems().IsEmpty() && Inventory->CanAddItemDefinition(Dash->Item, 1));
	TestNotNull(TEXT("The still-possessed pawn can pick up another item"), Inventory->TryGrantItem(Dash->Item));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaPurchasePawnSwapTest, "Arena.Progression.Rules.PawnSwapDuringPurchase",
	ArenaProgressionCombat::Flags)

bool FArenaPurchasePawnSwapTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	const auto Before = Scene.Shop->GetSnapshot();
	const FGameplayTag Channel = FGameplayTag::RequestGameplayTag(TEXT("Arena.Inventory.Message.StackChanged"));
	auto* Original = Scene.Player;
	bool bSwapped = false;
	FGameplayMessageListenerHandle Listener = UGameplayMessageSubsystem::Get(Scene.World).RegisterListener<FArenaInventoryChangeMessage>(
		Channel, [&](FGameplayTag, const FArenaInventoryChangeMessage& Message)
		{
			if (!bSwapped && Message.InventoryOwner == Inventory && Message.Delta > 0)
			{
				bSwapped = true;
				Scene.PC->UnPossess();
				Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home + FVector(0, 100, 0));
			}
		});
	Scene.Shop->RequestPurchase(TEXT("Dash"));
	Listener.Unregister();
	Scene.Tick(2);
	const auto& After = Scene.Shop->GetSnapshot();
	TestTrue(TEXT("The replacement pawn is the only live loadout"), bSwapped && Scene.PC->GetPawn() == Scene.Player &&
		Scene.Player != Original && After.Avatar == Scene.Player && Inventory->GetAllItems().Num() == 2 &&
		UArenaShurikenItemInstance::Find(Scene.Player) && UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player));
	TestTrue(TEXT("A grant interrupted by pawn replacement cannot charge or authorize the next life"),
		After.Balance == Before.Balance && After.Owned == Before.Owned && !Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility));
	Original->Destroy();
	return bSwapped && Scene.Buy(*this, {TEXT("Dash")});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaStartingLoadoutRecoveryTest, "Arena.Progression.Rules.StartingLoadoutRecovery",
	ArenaProgressionCombat::Flags)

bool FArenaStartingLoadoutRecoveryTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Dash"), TEXT("Bounce1")}))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	UClass* Roll = LoadClass<UGameplayAbility>(nullptr,
		TEXT("/Game/Blueprints/AbilitySystem/Abilities/Progression/GA_TDM_Roll.GA_TDM_Roll_C"));
	if (!TestNotNull(TEXT("Production inventory"), Inventory) || !TestNotNull(TEXT("Conflicting ability"), Roll))
	{
		return false;
	}

	const FArenaProgressionSnapshot Before = Scene.Shop->GetSnapshot();
	AddExpectedError(TEXT("Failed to grant starting secondary item"), EAutomationExpectedErrorFlags::Contains, 2);
	for (const bool bExplicitGrant : {true, false})
	{
		Scene.PC->UnPossess();
		Scene.Player->Destroy();
		Scene.Tick(2);
		FGameplayAbilitySpec Conflict(Roll, 1);
		Conflict.GetDynamicSpecSourceTags().AddTag(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special")));
		const FGameplayAbilitySpecHandle ConflictHandle = Scene.ASC->GiveAbility(Conflict);
		int32 ReadyCount = 0;
		AArenaPlayerState* State = Scene.PC->GetArenaPlayerState();
		const FDelegateHandle Listener = State->OnLoadoutChanged.AddLambda([&ReadyCount](APawn* Pawn)
		{
			if (Pawn)
			{
				++ReadyCount;
			}
		});
		Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home);
		Scene.Tick(3);
		const auto* Primary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade);
		TestTrue(TEXT("A partial loadout keeps the usable primary without announcing a ready life"),
			Primary && !Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade) &&
			ReadyCount == 0 && !Scene.Shop->GetSnapshot().Avatar && !Scene.Shop->CanShop());

		Scene.ASC->ClearAbility(ConflictHandle);
		if (bExplicitGrant)
		{
			TestNotNull(TEXT("Repair through the pickup path"), Inventory->TryGrantItem(Inventory->StartingLoadout.SecondaryItem));
		}
		else
		{
			Inventory->InitializeForPawn(Scene.Player);
		}
		Scene.Tick(2);
		const auto* Dash = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
		const auto& After = Scene.Shop->GetSnapshot();
		TestTrue(TEXT("The same pawn recovers the paid skill and grenade upgrade without charging twice"),
			After.Avatar == Scene.Player && Scene.Shop->CanShop() && After.Owned == Before.Owned && After.Balance == Before.Balance &&
			Primary && Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade) == Primary &&
			Primary->GetCurrentGrenadeDef() == Scene.Shop->Resolve(S::Primary).Grenade &&
			Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade) && Dash);
		const uint32 Revision = After.Revision;
		Inventory->InitializeForPawn(Scene.Player);
		TestNull(TEXT("Duplicate repair rejected"), Inventory->TryGrantItem(Inventory->StartingLoadout.SecondaryItem));
		TestTrue(TEXT("Readiness and paid grants are published once per life"), ReadyCount == 1 && After.Revision == Revision &&
			Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) == Dash && Inventory->GetAllItems().Num() == 3);

		Inventory->RemoveItemInstance(Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade));
		Inventory->InitializeForPawn(Scene.Player);
		TestTrue(TEXT("Retry cannot restore a deliberate removal or replay the paid skill"), ReadyCount == 1 &&
			After.Revision == Revision && !Inventory->FindItemInSlot(TAG_LoadoutType_Grenade_SecondaryGrenade) &&
			Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) == Dash && Scene.Shop->MatchesCurrentBuild(S::Mobility));
		State->OnLoadoutChanged.Remove(Listener);
	}

	// The two base items can be ready even though GAS cannot grant a paid skill yet.
	Scene.PC->UnPossess();
	Scene.Player->Destroy();
	Scene.Tick(2);
	FGameplayAbilitySpec MobilityConflict(Roll, 1);
	MobilityConflict.GetDynamicSpecSourceTags().AddTag(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Mobility")));
	const FGameplayAbilitySpecHandle MobilityHandle = Scene.ASC->GiveAbility(MobilityConflict);
	AddExpectedError(TEXT("Could not reapply upgrades"), EAutomationExpectedErrorFlags::Contains, 1);
	Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home);
	Scene.Tick(3);
	const auto* Primary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade);
	TestTrue(TEXT("A failed replay leaves both starting grants intact"), Primary &&
		Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade) && !Scene.Shop->CanShop() &&
		!Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility));
	Scene.ASC->ClearAbility(MobilityHandle);
	Inventory->InitializeForPawn(Scene.Player);
	const auto& Recovered = Scene.Shop->GetSnapshot();
	TestTrue(TEXT("Retry the failed replay without replacing the primary or paying again"),
		Scene.Shop->CanShop() && Recovered.Avatar == Scene.Player && Recovered.Balance == Before.Balance &&
		Recovered.Owned == Before.Owned && Primary && Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade) == Primary &&
		Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility));
	return Scene.Buy(*this, {TEXT("Return")});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaInventoryConsumptionTest, "Arena.Progression.Rules.InventoryConsumption",
	ArenaProgressionCombat::Flags)

bool FArenaInventoryConsumptionTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Dash")}))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	const auto* Dash = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
	const TSubclassOf<UArenaInventoryItemDefinition> Plain = UArenaInventoryItemDefinition::StaticClass();
	auto* First = Inventory->AddItemDefinition(Plain, 2);
	auto* Second = Inventory->AddItemDefinition(Plain, 4);
	if (!TestTrue(TEXT("A paid ability and two ordinary stacks"), Dash && First && Second && First != Second))
	{
		return false;
	}

	const UFunction* Consume = Inventory->FindFunction(GET_FUNCTION_NAME_CHECKED(UArenaInventoryManagerComponent, ConsumeItemsByDefinition));
	TestTrue(TEXT("Blueprint consumption is an explicit authority-only action"), Consume &&
		Consume->HasAllFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintAuthorityOnly) && !Consume->HasAnyFunctionFlags(FUNC_BlueprintPure));

	const auto Before = Inventory->GetAllItems();
	const FGameplayAbilitySpecHandle PaidGrant = Inventory->GetRecordedGrant(Dash);
	TArray<int32> Deltas;
	bool bNested = false;
	bool bSawFinalCount = true;
	const FGameplayTag Channel = FGameplayTag::RequestGameplayTag(TEXT("Arena.Inventory.Message.StackChanged"));
	FGameplayMessageListenerHandle Listener = UGameplayMessageSubsystem::Get(Scene.World).RegisterListener<FArenaInventoryChangeMessage>(
		Channel, [&](FGameplayTag, const FArenaInventoryChangeMessage& Message)
		{
			if (Message.InventoryOwner == Inventory)
			{
				Deltas.Add(Message.Delta);
				if (Deltas.Num() == 1)
				{
					bSawFinalCount = Inventory->GetTotalItemCountByDefinition(Plain) == 1;
					bNested = Inventory->ConsumeItemsByDefinition(Plain, 1);
				}
			}
		});

	TestFalse(TEXT("Insufficient combat stack"), Inventory->ConsumeItemsByDefinition(Dash->GetItemDef(), 2));
	TestFalse(TEXT("Combat grants require explicit removal"), Inventory->ConsumeItemsByDefinition(Dash->GetItemDef(), 1));
	TestFalse(TEXT("Reject a zero count"), Inventory->ConsumeItemsByDefinition(Plain, 0));
	TestFalse(TEXT("Reject a negative count"), Inventory->ConsumeItemsByDefinition(Plain, -1));
	TestFalse(TEXT("Reject a missing definition"), Inventory->ConsumeItemsByDefinition(nullptr, 1));
	TestFalse(TEXT("Reject insufficient total stock"), Inventory->ConsumeItemsByDefinition(Plain, 7));
	TestTrue(TEXT("All failures leave inventory, ability and notifications untouched"), Before == Inventory->GetAllItems() &&
		Inventory->GetTotalItemCountByDefinition(Plain) == 6 && Deltas.IsEmpty() &&
		PaidGrant.IsValid() && Inventory->GetRecordedGrant(Dash) == PaidGrant &&
		Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) == Dash && Scene.Shop->GetSnapshot().Owned.Contains(TEXT("Dash")));

	TestTrue(TEXT("Consume across stacks"), Inventory->ConsumeItemsByDefinition(Plain, 5));
	TestTrue(TEXT("Listeners see the full commit and cannot consume reentrantly"), bSawFinalCount && !bNested &&
		Deltas == TArray<int32>({-2, -3}) && Inventory->GetTotalItemCountByDefinition(Plain) == 1 &&
		!Inventory->GetAllItems().Contains(First) && Inventory->GetAllItems().Contains(Second));
	TestTrue(TEXT("Consume the exact remainder once"), Inventory->ConsumeItemsByDefinition(Plain, 1) &&
		Inventory->GetTotalItemCountByDefinition(Plain) == 0 && Deltas == TArray<int32>({-2, -3, -1}));
	Listener.Unregister();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaDeferredGrantRollbackTest, "Arena.Progression.Rules.DeferredGrantRollback",
	ArenaProgressionCombat::Flags)

bool FArenaDeferredGrantRollbackTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	const auto Before = Scene.Shop->GetSnapshot();
	const auto Items = Inventory->GetAllItems();
	const int32 SpecCount = Scene.ASC->GetActivatableAbilities().Num();
	UArenaInventoryItemInstance* Primary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade);
	const auto* Node = Scene.Tree->FindNode(TEXT("Dash"));
	if (!TestTrue(TEXT("Both proposed changes are valid by themselves"), Primary && Node && Inventory->CanAddItemDefinition(Node->Item, 1)))
	{
		return false;
	}

	const auto* Original = Primary->GetCurrentGrenadeDef();
	const uint32 Revision = Primary->GetConfigurationRevision();
	FArenaLoadoutChange Changes[2];
	Changes[0].Action = EArenaLoadoutAction::Configure;
	Changes[0].Slot = TAG_LoadoutType_Grenade_PrimaryGrenade;
	Changes[0].Item = Primary;
	Changes[0].Definition = Primary->GetItemDef();
	Changes[0].Grenade = Scene.Shop->Resolve(S::Primary, {TEXT("Recall1")}).Grenade;
	Changes[1].Slot = TAG_LoadoutType_Ability_MovementAbility;
	Changes[1].Definition = Node->Item;
	{
		// GiveAbility returns a real handle while locked, but the spec has not joined the activatable list.
		FScopedAbilityListLock Lock(*Scene.ASC);
		TestFalse(TEXT("A deferred grant aborts the entire batch"), Inventory->ApplyLoadoutChanges(MakeArrayView(Changes)));
		Scene.Shop->RequestPurchase(TEXT("Dash"));
	}
	Scene.Tick(2);
	const auto& After = Scene.Shop->GetSnapshot();
	TestTrue(TEXT("Releasing the GAS lock cannot resurrect a staged item or charge for it"),
		!Changes[1].Item && Scene.ASC->GetActivatableAbilities().Num() == SpecCount && Inventory->GetAllItems() == Items &&
		Before.Owned == After.Owned && Before.Balance == After.Balance && Before.Revision == After.Revision &&
		Primary->GetConfigurationRevision() == Revision && Primary->GetCurrentGrenadeDef() == Original &&
		Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade) == Primary);
	if (!TestTrue(TEXT("Exactly the same batch succeeds after unlocking"), Inventory->ApplyLoadoutChanges(MakeArrayView(Changes)) &&
		Changes[1].Item && Primary->GetCurrentGrenadeDef() == Changes[0].Grenade && Scene.ASC->GetActivatableAbilities().Num() == SpecCount + 1))
	{
		return false;
	}
	Inventory->RemoveItemInstance(Changes[1].Item);
	TestEqual(TEXT("The successful retry is fully revocable"), Scene.ASC->GetActivatableAbilities().Num(), SpecCount);
	return Scene.Buy(*this, {TEXT("Dash")});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionAtomicGrantTest, "Arena.Progression.Rules.AtomicGrant", ArenaProgressionCombat::Flags)

bool FArenaProgressionAtomicGrantTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	UClass* Roll = LoadClass<UGameplayAbility>(nullptr, TEXT("/Game/Blueprints/AbilitySystem/Abilities/Progression/GA_TDM_Roll.GA_TDM_Roll_C"));
	if (!TestNotNull(TEXT("Production roll class"), Roll))
	{
		return false;
	}

	// A pre-existing grant on the same input must fail the post-grant check and roll back only the new item.
	FGameplayAbilitySpec Conflict(Roll, 1);
	Conflict.GetDynamicSpecSourceTags().AddTag(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Mobility")));
	const auto Handle = Scene.ASC->GiveAbility(Conflict);
	const auto Before = Scene.Shop->GetSnapshot();
	const auto Items = Inventory->GetAllItems();
	const int32 Count = Scene.ASC->GetActivatableAbilities().Num();
	Scene.Shop->RequestPurchase(TEXT("Roll"));
	const auto& After = Scene.Shop->GetSnapshot();
	TestTrue(TEXT("Failed grant leaves the wallet and both other slots untouched"), Before.Revision == After.Revision &&
		Before.Owned == After.Owned && Before.Balance == After.Balance && Items == Inventory->GetAllItems());
	TestTrue(TEXT("Only the conflicting grant survives"), Scene.ASC->FindAbilitySpecFromHandle(Handle) &&
		Scene.ASC->GetActivatableAbilities().Num() == Count);
	Scene.ASC->ClearAbility(Handle);
	if (!Scene.Buy(*this, {TEXT("Roll"), TEXT("Refresh")}))
	{
		return false;
	}

	Scene.Shop->ProgressionDefinition = nullptr;
	Scene.LeaveChamber();
	UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Scene.Player);
	Health->DamageSelfDestruct(true);
	TestTrue(TEXT("Fall damage works without a talent definition"), Health->GetHealth() <= 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionRefundScopeTest, "Arena.Progression.Rules.RefundScope", ArenaProgressionCombat::Flags)

bool FArenaProgressionRefundScopeTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoSpawningRule))
	{
		return false;
	}

	Scene.LeaveChamber();
	if (!TestTrue(TEXT("Enter training"), Scene.ApplyTrainingEffect().IsValid() && Scene.Shop->AddTrainingCharge(35)) ||
		!Scene.Buy(*this, {TEXT("Roll")}))
	{
		return false;
	}
	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Primary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade);
	auto* Secondary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade);
	const auto* External = Scene.Shop->Resolve(EArenaTalentSlot::Secondary, {TEXT("Air1")}).Grenade;
	if (!TestTrue(TEXT("Another system changes only the secondary"), Primary && Secondary && External && Secondary->SetCurrentGrenadeDef(External)))
	{
		return false;
	}
	const uint32 PreviousRevision = Secondary->GetConfigurationRevision();
	Inventory->RemoveItemInstance(Primary);
	TestFalse(TEXT("Changes to unpaid slots do not block the reset prompt"), Scene.Shop->HasBlockedTrainingRefund());
	TestTrue(TEXT("A skill refund does not require an unrelated primary"), Scene.Shop->RefundTrainingBuild());
	TestTrue(TEXT("Only the purchased skill is revoked"), !Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) &&
		!Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade) && Scene.Shop->GetSnapshot().Balance == 35 &&
		Scene.Shop->GetSnapshot().Owned.IsEmpty());
	TestTrue(TEXT("The external grenade configuration remains untouched"),
		Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade) == Secondary && Secondary->GetCurrentGrenadeDef() == External &&
		Secondary->GetConfigurationRevision() == PreviousRevision);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionExternalGrenadeTest, "Arena.Progression.Rules.RefundRejectsExternalGrenade", ArenaProgressionCombat::Flags)

bool FArenaProgressionExternalGrenadeTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoSpawningRule))
	{
		return false;
	}
	Scene.LeaveChamber();
	if (!TestTrue(TEXT("Enter training"), Scene.ApplyTrainingEffect().IsValid() && Scene.Shop->AddTrainingCharge(35)) ||
		!Scene.Buy(*this, {TEXT("Roll"), TEXT("Recall1"), TEXT("Air1")}))
	{
		return false;
	}
	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Primary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade);
	auto* Previous = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade);
	auto* Skill = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
	if (!TestTrue(TEXT("Every purchased slot is ready"), Primary && Previous && Skill))
	{
		return false;
	}
	const FArenaProgressionSnapshot Before = Scene.Shop->GetSnapshot();
	const uint32 PrimaryRevision = Primary->GetConfigurationRevision();
	const auto* Upgrade = Previous->GetCurrentGrenadeDef();
	Inventory->RemoveItemInstance(Previous);
	auto* External = Inventory->TryGrantItem(Inventory->StartingLoadout.SecondaryItem);
	if (!TestTrue(TEXT("A replacement can have an identical configuration"),
		External && External != Previous && External->SetCurrentGrenadeDef(Upgrade)))
	{
		return false;
	}
	TestTrue(TEXT("The owner is told which grenade changed"), Scene.Shop->HasBlockedTrainingRefund() &&
		Scene.Shop->GetSnapshot().IsSlotUnavailable(S::Secondary) && Scene.Shop->MatchesCurrentBuild(S::Primary));
	TestFalse(TEXT("A matching external grenade is not owned by the purchase"), Scene.Shop->RefundTrainingBuild());
	const auto& After = Scene.Shop->GetSnapshot();
	TestTrue(TEXT("Failed preflight changes no other item or wallet entry"),
		Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) == Skill && Primary->GetConfigurationRevision() == PrimaryRevision &&
		External->GetCurrentGrenadeDef() == Upgrade && Before.Revision == After.Revision && Before.Owned == After.Owned && Before.Balance == After.Balance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionExternalRevisionTest, "Arena.Progression.Rules.ExternalRevision",
	ArenaProgressionCombat::Flags)

bool FArenaProgressionExternalRevisionTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Dash")}))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	auto* Dash = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
	const FActiveGameplayEffectHandle Access = Scene.ApplyTrainingEffect();
	if (!TestTrue(TEXT("Paid mobility in training"), Access.IsValid() && Dash && Dash->GetSkillSettings<FArenaMobilitySettings>()))
	{
		return false;
	}

	const auto Before = Scene.Shop->GetSnapshot();
	const FArenaMobilitySettings Initial = *Dash->GetSkillSettings<FArenaMobilitySettings>();
	FArenaMobilitySettings Changed = Initial;
	Changed.ReturnWindowSeconds = 1.5f;
	TestTrue(TEXT("Reverting the values does not restore the purchase revision"), Dash->SetSkillSettings(Changed) &&
		Dash->SetSkillSettings(Initial) && Scene.Shop->HasBlockedTrainingRefund() &&
		Scene.Shop->GetSnapshot().IsSlotUnavailable(S::Mobility) && !Scene.Shop->MatchesCurrentBuild(S::Mobility));
	TOptional<EArenaPurchaseResult> Reply;
	const FDelegateHandle Listener = Scene.Shop->OnPurchaseCompleted.AddLambda([&Reply](FName Id, EArenaPurchaseResult Result)
	{
		Reply = Result;
	});
	Scene.Shop->RequestPurchase(TEXT("Return"));
	Scene.Shop->OnPurchaseCompleted.Remove(Listener);
	TestTrue(TEXT("A direct request cannot bypass the disabled node"), Reply.IsSet() && Reply.GetValue() == EArenaPurchaseResult::InvalidLoadout);
	TestFalse(TEXT("External configuration cannot be refunded"), Scene.Shop->RefundTrainingBuild());
	const auto& State = Scene.Shop->GetSnapshot();
	TestTrue(TEXT("Both rejections preserve the ledger and grant"), State.Balance == Before.Balance && State.Revision == Before.Revision &&
		State.Owned == Before.Owned && Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) == Dash);
	TestTrue(TEXT("Another slot is still editable"), Scene.Buy(*this, {TEXT("Bounce1")}) && Scene.Shop->HasBlockedTrainingRefund());

	Scene.PC->UnPossess();
	Scene.Player->Destroy();
	Scene.Tick(2);
	Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home);
	Scene.Tick(3);
	TestTrue(TEXT("Respawn recreates a clean and editable paid build"), State.Avatar == Scene.Player && !State.IsSlotUnavailable(S::Mobility) &&
		!Scene.Shop->HasBlockedTrainingRefund() && Scene.Shop->MatchesCurrentBuild(S::Mobility) &&
		Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) != Dash);
	TestTrue(TEXT("Upgrade and full reset work again"), Scene.Buy(*this, {TEXT("Return")}) &&
		Scene.Shop->RefundTrainingBuild() && State.Owned.IsEmpty() && State.Balance == 35);
	Scene.ASC->RemoveActiveGameplayEffect(Access);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionExternalRollTest, "Arena.Progression.Rules.RefundRejectsExternalRoll", ArenaProgressionCombat::Flags)

bool FArenaProgressionExternalRollTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this, ESceneSetup::NoSpawningRule))
	{
		return false;
	}

	Scene.LeaveChamber();
	const FArenaTalentNode* Roll = Scene.Tree->FindNode(TEXT("Roll"));
	const FActiveGameplayEffectHandle Access = Scene.ApplyTrainingEffect();
	if (!TestTrue(TEXT("Training grants access outside the chamber"), Access.IsValid() && Scene.Shop->HasTrainingAccess()) ||
		!TestTrue(TEXT("Fund a single roll in training"), Roll && Roll->Item && Scene.Shop->AddTrainingCharge(Roll->Cost)) ||
		!Scene.Buy(*this, {TEXT("Roll")}))
	{
		return false;
	}

	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	UArenaInventoryItemInstance* Purchased = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
	const auto* Settings = Purchased ? Purchased->GetSkillSettings<FArenaMobilitySettings>() : nullptr;
	if (!TestNotNull(TEXT("The purchased roll has mobility settings"), Settings))
	{
		return false;
	}
	const FArenaMobilitySettings PurchasedSettings = *Settings;
	const FArenaProgressionSnapshot Before = Scene.Shop->GetSnapshot();
	Inventory->RemoveItemInstance(Purchased);
	if (!TestTrue(TEXT("Grant a new roll outside the shop"), Inventory->TryGrantItem(Roll->Item) != nullptr))
	{
		return false;
	}

	UArenaInventoryItemInstance* External = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
	const auto* ExternalSettings = External ? External->GetSkillSettings<FArenaMobilitySettings>() : nullptr;
	if (!TestTrue(TEXT("The replacement matches the purchased definition and settings but has a different identity"),
		External && External != Purchased && External->GetItemDef() == Roll->Item && ExternalSettings && *ExternalSettings == PurchasedSettings) ||
		!TestTrue(TEXT("The player is still eligible to refund"), Scene.Shop->HasTrainingAccess() && Scene.Shop->CanOpenTalentTree()))
	{
		return false;
	}

	TestTrue(TEXT("A fresh owner view must recognize the replacement"), Scene.Shop->HasBlockedTrainingRefund() &&
		Scene.Shop->GetSnapshot().IsSlotUnavailable(S::Mobility));
	TestFalse(TEXT("Training cannot refund an externally granted roll"), Scene.Shop->RefundTrainingBuild());
	const FArenaProgressionSnapshot& After = Scene.Shop->GetSnapshot();
	TestTrue(TEXT("Rejection preserves the purchase, balance and revision"),
		After.Owned == Before.Owned && After.Balance == Before.Balance && After.Revision == Before.Revision);
	TestTrue(TEXT("The external item and its ability remain granted"),
		Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) == External);
	Scene.ASC->RemoveActiveGameplayEffect(Access);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionLiveRefundTest, "Arena.Progression.Combat.RefundDuringFlight", ArenaProgressionCombat::Flags)

bool FArenaProgressionLiveRefundTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Recall1"), TEXT("Recall2"), TEXT("Recall3"), TEXT("Fan"),
		TEXT("Air1"), TEXT("Air2"), TEXT("Air3"), TEXT("Split"), TEXT("Dash")}))
	{
		return false;
	}

	const auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	const auto* Primary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade);
	const auto* Secondary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade);
	const auto* Fan = Primary->GetCurrentGrenadeDef();
	const auto* AirSplit = Secondary->GetCurrentGrenadeDef();
	UArenaShurikenItemInstance::Find(Scene.Player)->BeginBladeVolley();
	auto* Blade = CastChecked<AArenaReturningShuriken>(Scene.Throw(S::Primary, Scene.Home + FVector(100, 0, 30)));
	auto* Grenade = CastChecked<AArenaTacticalGrenade>(Scene.Throw(S::Secondary, FVector(0, 0, 580)));
	Scene.Tick(4);
	TestFalse(TEXT("A normal room cannot refund a purchase"), Scene.Shop->RefundTrainingBuild());

	auto* Gear = Scene.Player->FindComponentByClass<UArenaEquipmentManagerComponent>();
	auto* BladeItem = UArenaShurikenItemInstance::Find(Scene.Player);
	auto* Tactical = UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player);
	if (!TestTrue(TEXT("Both commands are available before removing cosmetics"),
		Gear && BladeItem && BladeItem->GetCommand().Action == EArenaBladeAction::Recall &&
		Tactical && Tactical->GetTacticalCommand().Target == Grenade))
	{
		return false;
	}
	const FArenaBladeCommand Before = BladeItem->GetCommand();
	const uint32 TacticalRevision = Tactical->GetTacticalCommand().Revision;
	Gear->UnequipAll();
	TestTrue(TEXT("Removing both cosmetics leaves active commands, projectiles and grants intact"),
		Gear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass()).IsEmpty() &&
		UArenaShurikenItemInstance::Find(Scene.Player) == BladeItem && BladeItem->GetCommand() == Before &&
		BladeItem->GetActiveShuriken() == Blade && UArenaGameplayAbility_GrenadeFire::FindSecondary(Scene.Player) == Tactical &&
		Tactical->GetTacticalCommand().Target == Grenade && Tactical->GetTacticalCommand().Revision == TacticalRevision);
	const FActiveGameplayEffectHandle Access = Scene.ApplyTrainingEffect();
	if (!TestTrue(TEXT("Training GE applied"), Access.IsValid()) ||
		!TestTrue(TEXT("No mode flag is required to refund"), Scene.Shop->RefundTrainingBuild()))
	{
		return false;
	}
	Scene.ASC->RemoveActiveGameplayEffect(Access);
	TestFalse(TEXT("Removing the GE revokes training permission"), Scene.Shop->HasTrainingAccess());
	TestTrue(TEXT("Previous instances are restored to both base definitions"), Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade) == Primary &&
		Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade) == Secondary && Primary->GetCurrentGrenadeDef() == Scene.Shop->Resolve(S::Primary, {}).Grenade &&
		Secondary->GetCurrentGrenadeDef() == Scene.Shop->Resolve(S::Secondary, {}).Grenade && Scene.Shop->GetSnapshot().Balance == 35);
	if (!TestTrue(TEXT("Refund preserves both projectiles and their launch definitions"),
		IsValid(Blade) && Blade->GetGrenadeDefinitionData() == Fan && IsValid(Grenade) && Grenade->GetGrenadeDefinitionData() == AirSplit))
	{
		return false;
	}
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	TestTrue(TEXT("Old grenade still suspends"), Grenade->IsSuspended());
	Scene.Input(TEXT("InputTag.Grenade.Primary"));
	Scene.Tick(18);
	TestTrue(TEXT("A refunded blade can return but no longer awards a bonus"),
		!IsValid(Blade) && UArenaShurikenItemInstance::Find(Scene.Player)->GetCommand().Action != EArenaBladeAction::Bonus);
	Scene.Input(TEXT("InputTag.Grenade.Special"));
	TestFalse(TEXT("Old grenade can still detonate remotely"), IsValid(Grenade));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionFullKitTest, "Arena.Progression.Rules.FullKitAcrossLives", ArenaProgressionCombat::Flags)

bool FArenaProgressionFullKitTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}
	const TArray<FName> Build = {
		TEXT("Recall1"), TEXT("Recall2"), TEXT("Recall3"), TEXT("Fan"),
		TEXT("Trap1"), TEXT("Trap2"), TEXT("Trap3"), TEXT("Fire"),
		TEXT("Roll"), TEXT("Refresh"), TEXT("Spider"), TEXT("Ambush")
	};
	for (FName Invalid : {FName(TEXT("NotInTree")), FName(TEXT("Split")), FName(TEXT("Return")), FName(TEXT("Recall3"))})
	{
		Scene.Shop->RequestPurchase(Invalid);
	}
	TestTrue(TEXT("Invalid or premature RPCs leave the balance and kit unchanged"),
		Scene.Shop->GetSnapshot().Owned.IsEmpty() && Scene.Shop->GetSnapshot().Balance == 35);
	if (!Scene.Buy(*this, Build))
	{
		return false;
	}
	auto* Inventory = Scene.PC->FindComponentByClass<UArenaInventoryManagerComponent>();
	for (int32 Life = 0; Life < 3; ++Life)
	{
		const auto& State = Scene.Shop->GetSnapshot();
		TestTrue(TEXT("Entire 35 point build is retained"), State.Balance == 0 && State.Owned == Build && Scene.Shop->CanShop());
		TestEqual(TEXT("Only the four required inventory items exist"), Inventory->GetAllItems().Num(), 4);
		for (FName Input : {FName(TEXT("InputTag.Grenade.Primary")), FName(TEXT("InputTag.Grenade.Special")),
			FName(TEXT("InputTag.Mobility")), FName(TEXT("InputTag.Deploy"))})
		{
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Input);
			int32 Count = 0;
			for (const FGameplayAbilitySpec& Spec : Scene.ASC->GetActivatableAbilities())
			{
				if (!Spec.PendingRemove && Spec.GetDynamicSpecSourceTags().HasTagExact(Tag))
				{
					++Count;
				}
			}
			TestEqual(FString::Printf(TEXT("One live grant for %s"), *Input.ToString()), Count, 1);
		}
		const TArray<UArenaInventoryItemInstance*> ItemsBefore = Inventory->GetAllItems();
		const uint32 RevisionBefore = State.Revision;
		Scene.Shop->RequestPurchase(TEXT("Dash"));
		Scene.Shop->RequestPurchase(TEXT("Burst"));
		Scene.Shop->RequestPurchase(TEXT("Roll"));
		TestTrue(TEXT("Conflicting and duplicate purchases preserve all four item instances"),
			State.Owned == Build && State.Balance == 0 && State.Revision == RevisionBefore && Inventory->GetAllItems() == ItemsBefore &&
			Scene.Shop->Resolve(S::Mobility).Has(M::RefreshPrimary) && Scene.Shop->Resolve(S::Deployment).Has(M::AmbushRadiusCm));
		if (Life < 2)
		{
			Scene.LeaveChamber();
			UArenaShurikenItemInstance::Find(Scene.Player)->BeginBladeVolley();
			AArenaGrenadeBase* Blade = Scene.Throw(S::Primary, FVector(0, 0, 110));
			TestTrue(TEXT("A paid recall blade is tracked before death"), IsValid(Blade) && UArenaShurikenItemInstance::Find(Scene.Player)->GetActiveShuriken() == Blade);
			UArenaHealthComponent::FindHealthComponent(Scene.Player)->DamageSelfDestruct(Life == 1);
			Scene.PC->UnPossess();
			Scene.Player->Destroy();
			Scene.Tick(2);
			TestFalse(TEXT("Death cleans up a pending volley"), IsValid(Blade));
			Scene.Player = Scene.SpawnPlayer(Scene.PC, Scene.Home);
			Scene.Tick(3);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaPosthumousBladeTest, "Arena.Progression.Combat.PosthumousBlade", ArenaProgressionCombat::Flags)

bool FArenaPosthumousBladeTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	TGuardValue<uint64> RestoreFrame(GFrameCounter, GFrameCounter);
	for (const bool bDestroyPawn : {false, true})
	{
		FMatchScene Scene;
		if (!Scene.Start(*this) || (bDestroyPawn && !Scene.Buy(*this, {TEXT("Bounce1"), TEXT("Bounce2"), TEXT("Bounce3"), TEXT("Fan")})))
		{
			return false;
		}

		Scene.LeaveChamber();
		Scene.Enemy->SetActorLocation(FVector(425, 0, 98));
		auto* Blade = Cast<AArenaReturningShuriken>(Scene.Throw(S::Primary, FVector(0, 0, 115)));
		if (!TestTrue(TEXT("Launched a non-recall blade"), IsValid(Blade) && !Blade->CanRecall()))
		{
			return false;
		}
		UArenaHealthComponent::FindHealthComponent(Scene.Player)->DamageSelfDestruct(false);
		Scene.PC->UnPossess();
		if (bDestroyPawn)
		{
			Scene.Player->Destroy();
		}
		const int32 Before = Scene.Shop->GetSnapshot().Balance;
		Scene.Tick(1);
		TestTrue(TEXT("The released blade continues without its controller or pawn"),
			IsValid(Blade) && Blade->GetActorLocation().X > 0.0 && Blade->GetSourceAbilitySystem() == Scene.ASC);
		Scene.Tick(18);
		TestNull(TEXT("The thrower is still waiting for respawn"), Scene.PC->GetPawn());
		TestEqual(TEXT("The blade hits an enemy after unpossession"), UArenaHealthComponent::FindHealthComponent(Scene.Enemy)->GetHealth(), 0.0f);
		TestEqual(TEXT("The original player receives a single kill award"), Scene.Shop->GetSnapshot().Balance, Before + 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaDelayedPayloadTeamTest, "Arena.Progression.Combat.DelayedPayloadTeam", ArenaProgressionCombat::Flags)

bool FArenaDelayedPayloadTeamTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	TGuardValue<uint64> RestoreFrame(GFrameCounter, GFrameCounter);
	FMatchScene Scene;
	if (!Scene.Start(*this) || !Scene.Buy(*this, {TEXT("Drone"), TEXT("Air1"), TEXT("Air2"), TEXT("Air3"), TEXT("Split")}))
	{
		return false;
	}
	Scene.LeaveChamber();
	const auto* Payload = Scene.Shop->Resolve(S::Deployment).Deployment->Payload.Get();
	const auto* Split = Scene.Shop->Resolve(S::Secondary).Grenade;
	const int32 Team = Scene.PC->GetArenaPlayerState()->GetTeamId();
	if (!TestNotNull(TEXT("Drone is active"), Scene.Deploy(*this)))
	{
		return false;
	}
	auto* Mother = Scene.Throw(S::Secondary, FVector(0, 0, 650));
	if (!TestTrue(TEXT("Parent has an assigned team"), Mother && Team != INDEX_NONE && Mother->GetThrowerTeamId() == Team))
	{
		return false;
	}
	UArenaHealthComponent::FindHealthComponent(Scene.Player)->DamageSelfDestruct(false);
	Scene.PC->UnPossess();
	Scene.Player->Destroy();
	Mother->SetGrenadeExplosionTimer(0.0f);
	auto CountPayloads = [&](const UArenaGrenadeDefinitionData* Definition)
	{
		int32 Count = 0;
		for (AArenaGrenadeBase* Grenade : TActorRange<AArenaGrenadeBase>(Scene.World))
		{
			if (Grenade->GetGrenadeDefinitionData() == Definition)
			{
				++Count;
				TestEqual(TEXT("Delayed projectile retains its faction"), Grenade->GetThrowerTeamId(), Team);
				TestTrue(TEXT("Delayed projectile retains the original damage source"), Grenade->GetSourceAbilitySystem() == Scene.ASC);
			}
		}
		return Count;
	};
	TestEqual(TEXT("Three submunitions spawned after death"), CountPayloads(Split->Tactical.Submunition), 3);
	Scene.Tick(50);
	TestEqual(TEXT("Drone drops one new payload after death"), CountPayloads(Payload), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionBladeBlastTest, "Arena.Progression.Combat.BladeBlastFalloff", ArenaProgressionCombat::Flags)

bool FArenaProgressionBladeBlastTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	// Hit a narrow post head-on. Move the target sideways so only the blast can reach its capsule.
	Scene.Box(FVector(410, 0, 100), FVector(10, 5, 100));
	AArenaCharacter* Ally = Scene.SpawnPlayer(Scene.SpawnController(1), FVector(390, -100, 98));
	if (!TestNotNull(TEXT("Friendly target in blast radius"), Ally))
	{
		return false;
	}

	UAbilitySystemComponent* Victim = Scene.Enemy->GetAbilitySystemComponent();
	const FGameplayAttribute Health = UArenaHealthSet::GetHealthAttribute();
	const float FullHealth = Victim->GetNumericAttribute(UArenaHealthSet::GetMaxHealthAttribute());
	const float CapsuleRadius = Scene.Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const auto MeasureDamage = [&](FVector Target)
	{
		Scene.Enemy->SetActorLocation(Target);
		Victim->SetNumericAttributeBase(Health, FullHealth);
		AArenaGrenadeBase* Shot = Scene.Throw(S::Primary, FVector(0, 0, 98));
		TestNotNull(TEXT("A production blade launches"), Shot);
		Scene.Tick(8);
		TestFalse(TEXT("The blade detonates against the post"), IsValid(Shot));
		return FullHealth - Victim->GetNumericAttribute(Health);
	};

	TestEqual(TEXT("The post shields a target behind it"), MeasureDamage(FVector(510, 0, 98)), 0.0f);
	const auto DamageAt = [&](float Distance)
	{
		return MeasureDamage(FVector(390, CapsuleRadius + Distance, 98));
	};
	TestEqual(TEXT("No splash beyond the radius"), DamageAt(210.0f), 0.0f);
	TestEqual(TEXT("No damage on the outer edge"), DamageAt(200.0f), 0.0f);
	TestEqual(TEXT("Only chip damage just inside the edge"), DamageAt(190.0f), 1.0f);
	TestEqual(TEXT("Three-quarter radius damage"), DamageAt(150.0f), 6.0f);
	TestEqual(TEXT("Half radius damage"), DamageAt(100.0f), 20.0f);
	TestEqual(TEXT("Quarter radius damage"), DamageAt(50.0f), 50.0f);
	TestEqual(TEXT("Point-blank splash retains full damage"), DamageAt(15.0f), 100.0f);
	TestEqual(TEXT("Nearby allies ignore the blast"), Ally->GetAbilitySystemComponent()->GetNumericAttribute(Health), FullHealth);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionImpactCreditTest, "Arena.Progression.Combat.LethalContactOnce", ArenaProgressionCombat::Flags)

bool FArenaProgressionImpactCreditTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}
	Scene.Enemy->SetActorLocation(FVector(425, 0, 98));
	UAbilitySystemComponent* Victim = Scene.Enemy->GetAbilitySystemComponent();
	const UArenaGrenadeDefinitionData* Blade = Scene.Shop->Resolve(S::Primary).Grenade;
	int32 DirectHits = 0;
	int32 BlastHits = 0;
	const FDelegateHandle Handle = Victim->OnGameplayEffectAppliedDelegateToSelf.AddLambda(
		[&](UAbilitySystemComponent*, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle)
		{
			if (Spec.Def && Spec.GetContext().GetSourceObject() == Blade)
			{
				DirectHits += Spec.Def->GetClass() == Blade->DirectHitGameplayEffect ? 1 : 0;
				BlastHits += Spec.Def->GetClass() == Blade->ExplosionGameplayEffect ? 1 : 0;
			}
		});
	AArenaGrenadeBase* Shot = Scene.Throw(S::Primary, FVector(0, 0, 115));
	Scene.Tick(15);
	Victim->OnGameplayEffectAppliedDelegateToSelf.Remove(Handle);
	TestFalse(TEXT("Initial blade detonates on impact"), IsValid(Shot));
	TestEqual(TEXT("Exactly one lethal contact"), DirectHits, 1);
	TestEqual(TEXT("No redundant explosion effect on a defeated pawn"), BlastHits, 0);
	TestEqual(TEXT("One kill awarded"), Scene.Shop->GetSnapshot().Balance, 37);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionGrenadeSourceTest, "Arena.Progression.Combat.ReplicatingGrenadeSource", ArenaProgressionCombat::Flags)

bool FArenaProgressionGrenadeSourceTest::RunTest(const FString& Parameters)
{
	using namespace ArenaProgressionCombat;
	FMatchScene Scene;
	if (!Scene.Start(*this))
	{
		return false;
	}

	for (FName Input : {FName(TEXT("InputTag.Grenade.Primary")), FName(TEXT("InputTag.Grenade.Special"))})
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Input);
		auto FindSlot = [Tag](UArenaAbilitySystemComponent* ASC) -> FGameplayAbilitySpec*
		{
			for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
			{
				if (Spec.GetDynamicSpecSourceTags().HasTagExact(Tag))
				{
					return ASC->FindAbilitySpecFromHandle(Spec.Handle);
				}
			}
			return nullptr;
		};
		FGameplayAbilitySpec* Slot = FindSlot(Scene.ASC);
		const FGameplayAbilitySpec* Other = FindSlot(Scene.Enemy->GetArenaAbilitySystemComponent());
		const auto* Ability = Slot ? Cast<UArenaGameplayAbility_GrenadeFire>(Slot->GetPrimaryInstance()) : nullptr;
		if (!TestTrue(TEXT("Both characters received the production grenade"), Ability && Other && Other->SourceObject.IsValid()))
		{
			return false;
		}

		auto CanActivate = [&Scene, Slot, Ability]()
		{
			return Ability->CanActivateAbility(Slot->Handle, Scene.ASC->AbilityActorInfo.Get(), nullptr, nullptr, nullptr);
		};
		TestTrue(TEXT("The initial source permits activation"), CanActivate());
		// Reproduce independent replication of the spec and the originating item.
		const auto Original = Slot->SourceObject;
		Slot->SourceObject.Reset();
		TestFalse(TEXT("A spec awaiting its item cannot fire"), CanActivate());
		Slot->SourceObject = NewObject<UArenaEquipmentInstance>(Scene.Player);
		TestFalse(TEXT("A cosmetic can never be a combat source"), CanActivate());
		Slot->SourceObject = Other->SourceObject;
		TestFalse(TEXT("A valid grant on a different avatar cannot fire"), CanActivate());
		for (const FGameplayAbilitySpec& OtherSlot : Scene.ASC->GetActivatableAbilities())
		{
			if (OtherSlot.Handle != Slot->Handle && OtherSlot.SourceObject.IsValid() && OtherSlot.SourceObject->IsA<UArenaInventoryItemInstance>())
			{
				Slot->SourceObject = OtherSlot.SourceObject;
				TestFalse(TEXT("An item for the opposite slot cannot fire"), CanActivate());
				break;
			}
		}
		Slot->SourceObject = Original;
		TestTrue(TEXT("The real slot works as soon as its references resolve"), CanActivate());

		const bool bPrimary = Input == TEXT("InputTag.Grenade.Primary");
		const S Type = bPrimary ? S::Primary : S::Secondary;
		const FName Next = bPrimary ? TEXT("Recall1") : TEXT("Air1");
		auto* Item = CastChecked<UArenaInventoryItemInstance>(Original.Get());
		const auto* Base = Item->GetCurrentGrenadeDef();
		const auto* Upgrade = Scene.Shop->Resolve(Type, {Next}).Grenade;
		const uint32 BaseRevision = Item->GetConfigurationRevision();
		auto* Invalid = DuplicateObject<UArenaGrenadeDefinitionData>(Base, GetTransientPackage());
		Invalid->GrenadeClass = nullptr;
		TestFalse(TEXT("A matching cooldown tag cannot make a malformed projectile usable"), Item->SetCurrentGrenadeDef(Invalid));
		TestTrue(TEXT("A failed swap preserves the usable configuration and version"),
			Item->GetCurrentGrenadeDef() == Base && Item->GetConfigurationRevision() == BaseRevision && CanActivate());
		FGameplayEventData Previous;
		TestTrue(TEXT("The current input is ready"), Ability->BuildInputEvent(*Slot, Previous) &&
			Ability->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &Previous));
		TestTrue(TEXT("The input identifies this exact item"), Previous.OptionalObject2.Get() == Item);
		FGameplayEventData WrongSource = Previous;
		WrongSource.OptionalObject2 = NewObject<UArenaInventoryItemInstance>(Item->GetOuter());
		TestFalse(TEXT("A different item on the same controller cannot replay the command"),
			Ability->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &WrongSource));
		TestTrue(TEXT("An external item change is independent of the wallet"), Item->SetCurrentGrenadeDef(Upgrade) && CanActivate());
		TestFalse(TEXT("Reject an old command after changing the definition"),
			Ability->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &Previous));
		Item->SetCurrentGrenadeDef(Base);
		TestFalse(TEXT("Returning to the original definition still rejects the old command"),
			Ability->ShouldAbilityRespondToEvent(Scene.ASC->AbilityActorInfo.Get(), &Previous));
		if (!Scene.Buy(*this, {Next}))
		{
			return false;
		}
		TestTrue(TEXT("The first synchronized frame has the new definition"), CanActivate() && Item->GetCurrentGrenadeDef() == Upgrade);
		Item->SetCurrentGrenadeDef(Base);
		TestTrue(TEXT("An external reset is effective even while the old node remains owned"), CanActivate());
		Item->SetCurrentGrenadeDef(Upgrade);
		TestTrue(TEXT("Completing item replication unlocks the same spec"), CanActivate());
	}
	return true;
}

#endif
