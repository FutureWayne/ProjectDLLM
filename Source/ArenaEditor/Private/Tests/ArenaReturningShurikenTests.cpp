// Copyright Ludens Studio. All Rights Reserved.

#include "Tests/ArenaReturningShurikenTestTypes.h"

#include "AbilitySystem/ArenaAbilitySet.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameState/ArenaGameState.h"
#include "Player/ArenaPlayerController.h"
#include "Player/ArenaPlayerState.h"
#include "UObject/UnrealType.h"

void AArenaShurikenTestCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	// Possession on the server and OnRep_PlayerState on the client both require a valid ability set.
	const FObjectProperty* AbilitySetProperty = FindFieldChecked<FObjectProperty>(AArenaCharacter::StaticClass(), TEXT("AbilitySet"));
	AbilitySetProperty->SetObjectPropertyValue_InContainer(this, GetMutableDefault<UArenaAbilitySet>());
	GetCharacterMovement()->GravityScale = 0.0f;
	if (GetWorld()->WorldType == EWorldType::PIE)
	{
		GetMesh()->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr,
			TEXT("/Game/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin")));
	}
}

AArenaShurikenTestGameMode::AArenaShurikenTestGameMode()
{
	DefaultPawnClass = AArenaShurikenTestCharacter::StaticClass();
	GameStateClass = AArenaGameState::StaticClass();
}

void AArenaShurikenTestGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	PlayerStateClass = LoadClass<AArenaPlayerState>(nullptr,
		TEXT("/Game/Blueprints/Game/PlayerState/B_ArenaPlayerState.B_ArenaPlayerState_C"));
	PlayerControllerClass = LoadClass<AArenaPlayerController>(nullptr,
		TEXT("/Game/Blueprints/PlayerController/B_ArenaPlayerController.B_ArenaPlayerController_C"));
	Super::InitGame(MapName, Options, ErrorMessage);
}

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystemComponent.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.h"
#include "AbilitySystem/ArenaCombatSet.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "ArenaGameplayTags.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Inventory/ArenaShurikenItemInstance.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "GameMapsSettings.h"
#include "GameplayEffect.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "PlayInEditorDataTypes.h"
#include "Player/ArenaProgressionComponent.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "System/ArenaSystemStatics.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/ArenaIncendiaryTestPawn.h"
#include "UObject/Script.h"
#include "UObject/UObjectIterator.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Weapon/ArenaReturningShuriken.h"

namespace
{
	constexpr EAutomationTestFlags ReturningShurikenFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	struct FReturningShurikenWorld
	{
		UGameInstance* Instance = nullptr;
		UWorld* World = nullptr;
		AArenaIncendiaryTestPawn* Thrower = nullptr;

		FReturningShurikenWorld()
		{
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->InitializeStandalone();
			World = Instance->GetWorld();
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			World->GetWorldSettings()->NotifyBeginPlay();
			Thrower = SpawnPawn(FVector(0, 0, 200), 1);
		}

		~FReturningShurikenWorld()
		{
			World->BeginTearingDown();
			World->EndPlay(EEndPlayReason::Quit);
			Instance->Shutdown();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}

		void Tick(int32 Frames)
		{
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				// Tick functions and timers require distinct engine frames in a synthetic world.
				++GFrameCounter;
				World->Tick(LEVELTICK_All, 0.02f);
			}
		}

		AArenaIncendiaryTestPawn* SpawnPawn(FVector Location, uint8 Team = 2)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AArenaIncendiaryTestPawn* Pawn = World->SpawnActor<AArenaIncendiaryTestPawn>(Location, FRotator::ZeroRotator, Params);
			Pawn->Team = FGenericTeamId(Team);
			Pawn->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
			Pawn->AbilitySystem->InitAbilityActorInfo(Pawn, Pawn);
			Pawn->AbilitySystem->AddAttributeSetSubobject(Pawn->Health.Get());
			Pawn->AbilitySystem->AddAttributeSetSubobject(Pawn->Combat.Get());
			return Pawn;
		}

		static void SpawnWall(UWorld* InWorld, float CenterX)
		{
			AActor* Wall = InWorld->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
			Wall->SetRootComponent(Box);
			Box->InitBoxExtent(FVector(5, 1000, 500));
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetCollisionResponseToAllChannels(ECR_Block);
			Wall->SetActorLocation(FVector(CenterX, 0, 200));
			Box->SetMobility(EComponentMobility::Static);
			Box->RegisterComponent();
		}

		static AActor* FindAttachedBlade(AArenaReturningShuriken* Blade)
		{
			TArray<AActor*> Children;
			Blade->GetAttachedActors(Children);
			for (AActor* Child : Children)
			{
				const UStaticMeshComponent* Mesh = Child->FindComponentByClass<UStaticMeshComponent>();
				if (Mesh && Mesh->GetStaticMesh() && Mesh->IsVisible() && Mesh->GetComponentLocation().Equals(Blade->GetActorLocation(), 2.0))
				{
					return Child;
				}
			}
			return nullptr;
		}

		static AArenaReturningShuriken* Throw(APawn* Instigator)
		{
			// The item fragment is the non-returning starter. Spawn the original recall projectile explicitly.
			const UArenaGrenadeDefinitionData* Definition = LoadObject<UArenaGrenadeDefinitionData>(nullptr,
				TEXT("/Game/Blueprints/Weapon/Data/GrenadeData/PrimaryGrenade/DA_ShurikenGrenadeDef.DA_ShurikenGrenadeDef"));
			if (!Definition || !Definition->GrenadeClass)
			{
				return nullptr;
			}

			const FTransform Start(Instigator->GetActorLocation() + FVector(100, 0, 0));
			return Cast<AArenaReturningShuriken>(UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(
				Instigator->GetWorld(), Start, Definition, Instigator, Instigator));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaReturningShurikenCatchTest, "Arena.Grenade.ReturningShuriken.PierceStickTrackAndCatch", ReturningShurikenFlags)
bool FArenaReturningShurikenCatchTest::RunTest(const FString&)
{
	FReturningShurikenWorld Scene;
	FReturningShurikenWorld::SpawnWall(Scene.World, 1200.0f);
	AArenaIncendiaryTestPawn* First = Scene.SpawnPawn(FVector(350, 0, 200));
	AArenaIncendiaryTestPawn* Immune = Scene.SpawnPawn(FVector(550, 0, 200));
	Immune->AbilitySystem->AddLooseGameplayTag(TAG_Gameplay_DamageImmunity);
	AArenaIncendiaryTestPawn* Ally = Scene.SpawnPawn(FVector(650, 0, 200), 1);
	AArenaIncendiaryTestPawn* Second = Scene.SpawnPawn(FVector(800, 0, 200));
	AArenaIncendiaryTestPawn* BehindWall = Scene.SpawnPawn(FVector(1250, 0, 200));
	AArenaIncendiaryTestPawn* BesideWall = Scene.SpawnPawn(FVector(1170, -35, 185));
	AArenaReturningShuriken* Blade = FReturningShurikenWorld::Throw(Scene.Thrower);
	if (!TestNotNull(TEXT("Prototype definition spawns the returning projectile"), Blade))
	{
		return false;
	}

	const FDelegateHandle KillHandle = First->Health->OnOutOfHealth.AddLambda(
		[this](AActor*, AActor*, const FGameplayEffectSpec* Spec, float, float, float)
		{
			TestTrue(TEXT("Piercing damage carries the direct-hit marker"),
				Spec && Spec->GetDynamicAssetTags().HasTagExact(ArenaGameplayTags::DamageType_Grenade_DirectHit));
		});
	Scene.Tick(20);
	First->Health->OnOutOfHealth.Remove(KillHandle);
	TestEqual(TEXT("Outbound kills the first enemy"), First->Health->GetHealth(), 0.0f);
	TestEqual(TEXT("Immunity prevents damage"), Immune->Health->GetHealth(), 100.0f);
	TestEqual(TEXT("Allies are not killed by piercing hits"), Ally->Health->GetHealth(), 100.0f);
	TestEqual(TEXT("Outbound continues through characters to kill another enemy"), Second->Health->GetHealth(), 0.0f);
	TestEqual(TEXT("Terrain stops further direct hits"), BehindWall->Health->GetHealth(), 100.0f);
	if (!TestTrue(TEXT("Outbound terrain contact does not detonate"), IsValid(Blade)))
	{
		return false;
	}

	const FVector Stuck = Blade->GetActorLocation();
	TestTrue(TEXT("A lodged blade has no flight velocity"), Blade->GetVelocity().IsNearlyZero());
	TWeakObjectPtr<AActor> Cosmetic = FReturningShurikenWorld::FindAttachedBlade(Blade);
	TestTrue(TEXT("A visible mesh remains at the actual wall contact"), Cosmetic.IsValid());
	TestTrue(TEXT("Blade stops at the near wall surface"), Stuck.X > 1100.0 && Stuck.X <= 1200.0);
	Scene.Tick(200);
	if (!TestTrue(TEXT("Blade waits for manual recall without a fuse"), IsValid(Blade)))
	{
		return false;
	}
	TestTrue(TEXT("Stuck blade stays in place"), Blade->GetActorLocation().Equals(Stuck, 0.1));
	TestEqual(TEXT("No outbound blast reaches a nearby enemy"), BesideWall->Health->GetHealth(), 100.0f);
	TestTrue(TEXT("A stuck blade accepts manual recall"), Blade->RequestRecall());
	TestTrue(TEXT("Return velocity points back toward the thrower"),
		Blade->GetVelocity().GetSafeNormal().Equals((Scene.Thrower->GetActorLocation() - Stuck).GetSafeNormal(), 0.001));
	Scene.Tick(1);
	if (!TestTrue(TEXT("Recall detaches without detonating on the original surface"), IsValid(Blade)))
	{
		return false;
	}

	// Move after recall and place a new enemy on the updated path, well outside the original line.
	const FVector NewPosition(0, 850, 200);
	Scene.Thrower->SetActorLocation(NewPosition);
	AArenaIncendiaryTestPawn* Crossing = Scene.SpawnPawn(FMath::Lerp(Blade->GetActorLocation(), NewPosition, 0.5));
	AArenaIncendiaryTestPawn* Another = Scene.SpawnPawn(FMath::Lerp(Blade->GetActorLocation(), NewPosition, 0.75));
	AArenaIncendiaryTestPawn* Nearby = Scene.SpawnPawn(NewPosition + FVector(80, -10, 0));
	Scene.Tick(50);
	TestEqual(TEXT("Return tracks the moving thrower and kills the crossing enemy"), Crossing->Health->GetHealth(), 0.0f);
	TestEqual(TEXT("Return continues through the first enemy"), Another->Health->GetHealth(), 0.0f);
	TestFalse(TEXT("The thrower catches the returning projectile"), IsValid(Blade));
	TestFalse(TEXT("Catching the blade removes the attached cosmetic"), Cosmetic.IsValid());
	TestEqual(TEXT("Catch cannot kill the thrower"), Scene.Thrower->Health->GetHealth(), 100.0f);
	TestEqual(TEXT("Catch does not detonate beside the thrower"), Nearby->Health->GetHealth(), 100.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaDiscOwnerLifetimeTest, "Arena.Grenade.ReturningShuriken.DiscOwnerLifetime", ReturningShurikenFlags)

bool FArenaDiscOwnerLifetimeTest::RunTest(const FString& Parameters)
{
	const uint64 InitialFrame = GFrameCounter;
	ON_SCOPE_EXIT
	{
		GFrameCounter = InitialFrame;
	};

	FReturningShurikenWorld Scene;
	AArenaReturningShuriken* Blade = FReturningShurikenWorld::Throw(Scene.Thrower);
	if (!TestNotNull(TEXT("Returning shuriken spawns"), Blade))
	{
		return false;
	}
	AActor* Disc = FReturningShurikenWorld::FindAttachedBlade(Blade);
	if (!TestNotNull(TEXT("The projectile carries its flight cosmetic"), Disc))
	{
		return false;
	}

	// A client can receive the projectile's destruction before the separate cosmetic actor channel closes.
	FActorSpawnParameters Spawn;
	Spawn.Owner = Blade;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* LateDisc = Scene.World->SpawnActor<AActor>(Disc->GetClass(), Blade->GetActorLocation(), Blade->GetActorRotation(), Spawn);
	if (!TestNotNull(TEXT("Independent flight cosmetic spawns"), LateDisc))
	{
		return false;
	}
	LateDisc->AttachToActor(Blade, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	Scene.Tick(2);

	int32 InvalidReads = 0;
	const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
		[LateDisc, &InvalidReads](const UObject* Object, const FFrame&, const FBlueprintExceptionInfo& Info)
		{
			if (Object == LateDisc && Info.GetType() == EBlueprintExceptionType::AccessViolation)
			{
				++InvalidReads;
			}
		});
	ON_SCOPE_EXIT
	{
		FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
	};

	Blade->Destroy();
	TestTrue(TEXT("The late disc still ticks with an invalid owner"),
		IsValid(LateDisc) && LateDisc->IsActorTickEnabled() && !IsValid(LateDisc->GetOwner()));
	Scene.Tick(3);
	TestEqual(TEXT("Flight updates never read a destroyed projectile"), InvalidReads, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaReturningShurikenRangeTest, "Arena.Grenade.ReturningShuriken.ManualRecallAtRange", ReturningShurikenFlags)
bool FArenaReturningShurikenRangeTest::RunTest(const FString&)
{
	FReturningShurikenWorld Scene;
	AArenaReturningShuriken* Blade = FReturningShurikenWorld::Throw(Scene.Thrower);
	if (!TestNotNull(TEXT("Production shuriken spawns"), Blade))
	{
		return false;
	}

	Scene.Tick(40);
	if (!TestTrue(TEXT("An unobstructed throw waits in the air"), IsValid(Blade)))
	{
		return false;
	}
	const FVector Parked = Blade->GetActorLocation();
	TestTrue(TEXT("Flight stops at the range cap"), Parked.X > 2550.0 && Parked.X <= 2600.1);
	Scene.Tick(150);
	if (!TestTrue(TEXT("The slot cooldown never recalls the blade"), IsValid(Blade) && Blade->GetActorLocation().Equals(Parked)))
	{
		return false;
	}

	TestTrue(TEXT("Manual recall can retrieve a missed throw"), Blade->RequestRecall());
	TestFalse(TEXT("A repeated press cannot restart the return"), Blade->RequestRecall());
	Scene.Tick(40);
	TestFalse(TEXT("The missed throw can be caught"), IsValid(Blade));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaReturningShurikenBlastTest, "Arena.Grenade.ReturningShuriken.AirRecallAndTerrainBlast", ReturningShurikenFlags)
bool FArenaReturningShurikenBlastTest::RunTest(const FString&)
{
	FReturningShurikenWorld Scene;
	AArenaReturningShuriken* Blade = FReturningShurikenWorld::Throw(Scene.Thrower);
	if (!TestNotNull(TEXT("Production shuriken spawns"), Blade))
	{
		return false;
	}

	Scene.Tick(12);
	if (!TestTrue(TEXT("Projectile has cleared the future obstruction"), IsValid(Blade) && Blade->GetActorLocation().X > 1050.0))
	{
		return false;
	}
	FReturningShurikenWorld::SpawnWall(Scene.World, 600.0f);
	AArenaIncendiaryTestPawn* Crossing = Scene.SpawnPawn(FVector(1000, 0, 200));
	// The production blade sweeps 8 cm and the pawn capsule has a 20 cm radius. Only the 50 cm blast can hit this target.
	AArenaIncendiaryTestPawn* Exposed = Scene.SpawnPawn(FVector(630, 35, 190));
	AArenaIncendiaryTestPawn* Sheltered = Scene.SpawnPawn(FVector(572, 0, 190));
	TestTrue(TEXT("Recall also works in mid-flight"), Blade->RequestRecall());
	Scene.Tick(50);
	TestEqual(TEXT("Return pierces a character before the wall"), Crossing->Health->GetHealth(), 0.0f);
	TestFalse(TEXT("Terrain destroys the returning projectile"), IsValid(Blade));
	TestTrue(TEXT("Return impact applies blast damage off the flight path"), Exposed->Health->GetHealth() < 100.0f);
	TestEqual(TEXT("The obstruction stops both flight and blast"), Sheltered->Health->GetHealth(), 100.0f);
	return true;
}

namespace
{
	struct FShurikenPIESettings
	{
		TArray<FNetDriverDefinition> SavedDrivers = GEngine->NetDriverDefinitions;
		FSoftClassPath SavedInstance = GetDefault<UGameMapsSettings>()->GameInstanceClass;

		~FShurikenPIESettings()
		{
			GEngine->NetDriverDefinitions = SavedDrivers;
			GetMutableDefault<UGameMapsSettings>()->GameInstanceClass = SavedInstance;
		}

		bool IsFinished() const
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == EWorldType::PIE)
				{
					return false;
				}
			}
			return true;
		}
	};

	class FCheckShurikenRecall : public IAutomationLatentCommand
	{
	public:
		explicit FCheckShurikenRecall(FAutomationTestBase* InTest)
			: Test(InTest)
		{
		}

		virtual bool Update() override
		{
			if (GetCurrentRunTime() > 40.0)
			{
				Test->AddError(FString::Printf(TEXT("Owner recall timed out in stage %d"), Stage));
				return true;
			}

			UWorld* Server = nullptr;
			UWorld* Client = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (Context.WorldType == EWorldType::PIE && World && World->HasBegunPlay())
				{
					if (World->GetNetMode() == NM_ListenServer)
					{
						Server = World;
					}
					else if (World->GetNetMode() == NM_Client)
					{
						Client = World;
					}
				}
			}

			if (!Server || !Client || !Client->GetFirstPlayerController())
			{
				return false;
			}

			AArenaCharacter* LocalPawn = Cast<AArenaCharacter>(Client->GetFirstPlayerController()->GetPawn());
			if (!LocalPawn || !LocalPawn->GetAbilitySystemComponent() || LocalPawn->GetAbilitySystemComponent()->GetAvatarActor() != LocalPawn)
			{
				return false;
			}

			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Primary"));
			auto PressPrimary = [Client, LocalPawn, Tag]()
			{
				auto* PC = CastChecked<AArenaPlayerController>(Client->GetFirstPlayerController());
				UArenaAbilitySystemComponent* ASC = LocalPawn->GetArenaAbilitySystemComponent();
				PC->Input_AbilityInputTagPressed(Tag);
				ASC->ProcessAbilityInput(0.02f, false);
				PC->Input_AbilityInputTagReleased(Tag);
				ASC->ProcessAbilityInput(0.02f, false);
			};

			if (Stage == 0)
			{
				for (FConstPlayerControllerIterator It = Server->GetPlayerControllerIterator(); It; ++It)
				{
					if (!It->Get()->IsLocalController())
					{
						ServerPawn = Cast<AArenaCharacter>(It->Get()->GetPawn());
					}
				}
				UArenaShurikenItemInstance* Primary = UArenaShurikenItemInstance::Find(ServerPawn.Get());
				if (!Primary || !UArenaShurikenItemInstance::Find(LocalPawn))
				{
					return false;
				}

				FReturningShurikenWorld::SpawnWall(Server, 1200.0f);
				if (FApp::CanEverRender())
				{
					// Fire an ordinary blade alongside the recall blade. Only the server has the wall.
					const auto* Starter = LoadObject<UArenaGrenadeDefinitionData>(nullptr,
						TEXT("/Game/Blueprints/Weapon/Progression/DA_TDM_Blade.DA_TDM_Blade"));
					const FTransform Launch(FVector(100, 0, 200));
					if (!Test->TestNotNull(TEXT("Starting blade loads"), Starter) ||
						!Test->TestNotNull(TEXT("Starting blade launches"), UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(
							Server, Launch, Starter, ServerPawn.Get(), ServerPawn.Get())))
					{
						return true;
					}
				}
				Primary->BeginBladeVolley();
				ServerBlade = FReturningShurikenWorld::Throw(ServerPawn.Get());
				Primary->TrackShuriken(ServerBlade.Get());
				if (!Test->TestTrue(TEXT("Server registers the remote player's blade"),
					ServerBlade.IsValid() && Primary->GetActiveShuriken() == ServerBlade.Get()))
				{
					return true;
				}
				Stage = 1;
				return false;
			}

			UArenaShurikenItemInstance* Primary = UArenaShurikenItemInstance::Find(LocalPawn);
			UArenaShurikenItemInstance* Authority = UArenaShurikenItemInstance::Find(ServerPawn.Get());
			if (!Primary || !Authority)
			{
				return false;
			}

			UArenaAbilitySystemComponent* ASC = LocalPawn->GetArenaAbilitySystemComponent();
			UArenaAbilitySystemComponent* ServerASC = ServerPawn->GetArenaAbilitySystemComponent();
			const FGameplayAbilitySpec* Spec = ASC->GetActivatableAbilities().FindByPredicate([Tag](const FGameplayAbilitySpec& Candidate)
			{
				return Candidate.GetDynamicSpecSourceTags().HasTagExact(Tag);
			});
			const auto* Ability = Spec ? Cast<UArenaGameplayAbility_GrenadeFire>(Spec->GetPrimaryInstance()) : nullptr;
			const FGameplayAbilitySpec* ServerSpec = Spec ? ServerASC->FindAbilitySpecFromHandle(Spec->Handle) : nullptr;
			const auto* ServerAbility = ServerSpec ? Cast<UArenaGameplayAbility_GrenadeFire>(ServerSpec->GetPrimaryInstance()) : nullptr;
			if (!Ability || !ServerAbility)
			{
				return false;
			}
			const FGameplayAbilityActorInfo* ServerInfo = ServerASC->AbilityActorInfo.Get();
			if (Stage == 1)
			{
				if (FApp::CanEverRender() && !ClientImpactX.IsSet())
				{
					for (TObjectIterator<UNiagaraComponent> It; It; ++It)
					{
						if (It->GetWorld() == Client && It->IsActive() && It->GetAsset() &&
							It->GetAsset()->GetFName() == TEXT("NS_ShurikenGrenade_Explosion"))
						{
							ClientImpactX = It->GetComponentLocation().X;
							break;
						}
					}
					if (!ClientImpactX.IsSet())
					{
						return false;
					}
				}
				ClientBlade = Primary->GetActiveShuriken();
				if (!ServerBlade.IsValid() || !ClientBlade.IsValid() || ServerBlade->IsActorTickEnabled() ||
					!ClientBlade->GetActorLocation().Equals(ServerBlade->GetActorLocation(), 2.0) ||
					!FReturningShurikenWorld::FindAttachedBlade(ClientBlade.Get()))
				{
					return false;
				}

				if (Primary->GetCommand().Action != EArenaBladeAction::Recall ||
					!Ability->CanActivateAbility(Spec->Handle, ASC->AbilityActorInfo.Get(), nullptr, nullptr, nullptr))
				{
					return false;
				}

				if (ClientImpactX.IsSet())
				{
					Test->TestEqual(TEXT("Remote burst reaches the same wall as the lodged blade"),
						ClientImpactX.GetValue(), ServerBlade->GetActorLocation().X, 0.2);
				}
				Test->TestTrue(TEXT("Remote blade follows the authoritative wall stop"), ClientBlade->GetActorLocation().X > 1100.0);
				Test->TestTrue(TEXT("Stopped flight also clears the remote velocity"), ClientBlade->GetVelocity().IsNearlyZero());
				Test->TestFalse(TEXT("Client cannot change the projectile directly"), ClientBlade->RequestRecall());
				ServerAbility->BuildInputEvent(*ServerSpec, FirstRecall);
				Test->TestTrue(TEXT("A matching recall is valid before the press"), ServerAbility->ShouldAbilityRespondToEvent(ServerInfo, &FirstRecall));
				FGameplayEventData StaleThrow = FirstRecall;
				StaleThrow.InstancedEventData.GetMutable<FArenaBladeCommand>().Action = EArenaBladeAction::Throw;
				Test->TestFalse(TEXT("A client still missing its blade cannot start another throw"),
					ServerAbility->ShouldAbilityRespondToEvent(ServerInfo, &StaleThrow));
				FGameplayEventData WrongAvatar = FirstRecall;
				WrongAvatar.Instigator = Server->GetFirstPlayerController()->GetPawn();
				Test->TestFalse(TEXT("A press from another avatar is rejected"),
					ServerAbility->ShouldAbilityRespondToEvent(ServerInfo, &WrongAvatar));
				PressPrimary();
				Stage = 2;
				return false;
			}

			if (Stage == 2)
			{
				if (ServerBlade.IsValid() || ClientBlade.IsValid() || Primary->GetCommand().Action != EArenaBladeAction::Throw || Primary->GetActiveShuriken())
				{
					return false;
				}
				Test->TestNull(TEXT("Catch clears the server slot"), Authority->GetActiveShuriken());
				Test->TestEqual(TEXT("The recall never starts another volley"), Primary->GetCommand().Volley, 1u);
				Test->TestFalse(TEXT("A delayed recall cannot become an ordinary throw"),
					ServerAbility->ShouldAbilityRespondToEvent(ServerInfo, &FirstRecall));

				// Reproduce a fan returning at different times without tying the test to a particular frame rate.
				const UArenaProgressionComponent* Shop = UArenaProgressionComponent::Find(ServerPawn.Get());
				const FArenaTalentBuild Fan = Shop->Resolve(EArenaTalentSlot::Primary, {TEXT("Recall1"), TEXT("Recall2"), TEXT("Recall3"), TEXT("Fan")});
				if (!Test->TestTrue(TEXT("Fan retains its catch upgrade"), Fan.Grenade && Fan.Grenade->Shuriken.bCatchBonus && Authority->BeginBladeVolley()))
				{
					return true;
				}

				for (const float Offset : {100.0f, 500.0f})
				{
					const FTransform Start(ServerPawn->GetActorLocation() + FVector(Offset, 0, 0));
					ServerBlade = Cast<AArenaReturningShuriken>(UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(
						Server, Start, Fan.Grenade, ServerPawn.Get(), ServerPawn.Get()));
					if (!Test->TestTrue(TEXT("Fan blade spawned"), ServerBlade.IsValid()))
					{
						return true;
					}
					Authority->TrackShuriken(ServerBlade.Get());
				}
				Test->TestFalse(TEXT("The previous volley cannot recall a new one"),
					ServerAbility->ShouldAbilityRespondToEvent(ServerInfo, &FirstRecall));
				Authority->RecallVolley();
				ServerBlade->SetActorTickEnabled(false);
				Test->TestFalse(TEXT("Without a cooldown, returning blades still block a new throw"),
					ServerAbility->CheckCooldown(ServerSpec->Handle, ServerInfo, nullptr));
				Stage = 3;
				return false;
			}

			if (Stage == 3)
			{
				if (Primary->GetCommand().Action != EArenaBladeAction::Bonus || Authority->GetCommand().Action != EArenaBladeAction::Bonus)
				{
					return false;
				}
				Test->TestTrue(TEXT("First catch wins priority over the blade still returning"), ServerBlade.IsValid() && ServerBlade->IsReturning());
				ServerAbility->BuildInputEvent(*ServerSpec, FirstBonus);
				Test->TestTrue(TEXT("First catch grants the bonus"), ServerAbility->ShouldAbilityRespondToEvent(ServerInfo, &FirstBonus));
				PressPrimary();
				Stage = 4;
				return false;
			}

			if (Stage == 4)
			{
				if (Authority->GetCommand().Action != EArenaBladeAction::Wait || Primary->GetCommand().Action != EArenaBladeAction::Wait)
				{
					return false;
				}
				Test->TestFalse(TEXT("The same bonus cannot be spent twice"), ServerAbility->ShouldAbilityRespondToEvent(ServerInfo, &FirstBonus));
				Test->TestFalse(TEXT("A bonus does not start a cooldown"), ServerASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1));
				PressPrimary();
				ServerBlade->SetActorTickEnabled(true);
				Stage = 5;
				return false;
			}

			if (ServerBlade.IsValid() || Primary->GetCommand().Action == EArenaBladeAction::Wait)
			{
				return false;
			}
			Test->TestFalse(TEXT("Later catches do not renew a spent bonus"), Primary->GetCommand().Action == EArenaBladeAction::Bonus || Authority->GetCommand().Action == EArenaBladeAction::Bonus);
			Test->TestEqual(TEXT("A press during return never starts a third volley"), Authority->GetCommand().Volley, 2u);
			Test->TestTrue(TEXT("The primary unlocks on the last catch"), ServerAbility->CheckCooldown(ServerSpec->Handle, ServerInfo, nullptr));
			return true;
		}

	private:
		FAutomationTestBase* Test = nullptr;
		TWeakObjectPtr<AArenaCharacter> ServerPawn;
		TWeakObjectPtr<AArenaReturningShuriken> ServerBlade;
		TWeakObjectPtr<AArenaReturningShuriken> ClientBlade;
		TOptional<double> ClientImpactX;
		FGameplayEventData FirstRecall;
		FGameplayEventData FirstBonus;
		int32 Stage = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaReturningShurikenNetworkTest, "Arena.Grenade.ReturningShuriken.Network.OwnerRecall", ReturningShurikenFlags)
bool FArenaReturningShurikenNetworkTest::RunTest(const FString&)
{
	if (GEditor->PlayWorld)
	{
		AddError(TEXT("Run this regression without an active PIE session."));
		return false;
	}

	TSharedRef<FShurikenPIESettings> Saved = MakeShared<FShurikenPIESettings>();
	GetMutableDefault<UGameMapsSettings>()->GameInstanceClass = FSoftClassPath(UGameInstance::StaticClass());
	FNetDriverDefinition Driver;
	Driver.DefName = NAME_GameNetDriver;
	Driver.DriverClassName = TEXT("/Script/OnlineSubsystemUtils.IpNetDriver");
	Driver.DriverClassNameFallback = Driver.DriverClassName;
	GEngine->NetDriverDefinitions.RemoveAll([](const FNetDriverDefinition& Item)
	{
		return Item.DefName == NAME_GameNetDriver;
	});
	GEngine->NetDriverDefinitions.Add(Driver);

	UWorld* EditorWorld = FAutomationEditorCommonUtils::CreateNewMap();
	EditorWorld->GetWorldSettings()->DefaultGameMode = AArenaShurikenTestGameMode::StaticClass();
	EditorWorld->SpawnActor<APlayerStart>(FVector(0, 500, 200), FRotator::ZeroRotator);
	EditorWorld->SpawnActor<APlayerStart>(FVector(0, -500, 200), FRotator::ZeroRotator);
	ULevelEditorPlaySettings* Settings = NewObject<ULevelEditorPlaySettings>();
	Settings->SetPlayNetMode(PIE_ListenServer);
	Settings->SetPlayNumberOfClients(2);
	Settings->SetRunUnderOneProcess(true);
	int32 Port = 17947;
	FParse::Value(FCommandLine::Get(), TEXT("ArenaTestPort="), Port);
	Settings->SetServerPort(Port);
	Settings->SetClientWindowSize(FIntPoint(320, 240));
	FRequestPlaySessionParams Request;
	Request.EditorPlaySettings = Settings;
	Request.GameModeOverride = AArenaShurikenTestGameMode::StaticClass();
	Request.bAllowOnlineSubsystem = false;
	GEditor->RequestPlaySession(Request);
	ADD_LATENT_AUTOMATION_COMMAND(FCheckShurikenRecall(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Saved]()
	{
		return Saved->IsFinished();
	}));
	return true;
}

#endif
