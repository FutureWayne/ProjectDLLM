// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Actor/ArenaGroundAreaEffect.h"
#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "Components/SceneComponent.h"
#include "Components/Widget.h"
#include "Engine/Engine.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Equipment/ArenaEquipmentInstance.h"
#include "Equipment/ArenaEquipmentManagerComponent.h"
#include "GameplayEffect.h"
#include "GameState/ArenaGameState.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Inventory/ArenaShurikenItemInstance.h"
#include "Inventory/ArenaTacticalGrenadeItemInstance.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Player/ArenaPlayerController.h"
#include "Player/ArenaPlayerState.h"
#include "Player/ArenaProgressionComponent.h"
#include "Tests/ArenaSpawnGateTests.h"
#include "UI/Widget/ArenaPreparationWidget.h"
#include "UnrealClient.h"
#include "Weapon/ArenaDeploymentDefinitionData.h"

namespace ArenaProgressionProcess
{
	bool IsLoopbackRun()
	{
		const TCHAR* Args = FCommandLine::Get();
		FString Bind;
		return FParse::Param(Args, TEXT("ArenaTalentLoopback")) && FParse::Param(Args, TEXT("NoSteam")) &&
			FParse::Value(Args, TEXT("MULTIHOME="), Bind) && Bind == TEXT("127.0.0.1");
	}

	const UArenaPreparationWidget* FindPreparationWidget(const UWorld* World)
	{
		for (TObjectIterator<UArenaPreparationWidget> It; It; ++It)
		{
			if (It->GetWorld() == World && It->IsInViewport())
			{
				return *It;
			}
		}
		return nullptr;
	}

	bool CountdownVisible(const UWorld* World)
	{
		const UArenaPreparationWidget* Widget = FindPreparationWidget(World);
		const UWidget* Countdown = Widget ? Widget->GetWidgetFromName(TEXT("CenterCountdown")) : nullptr;
		return Countdown && Widget->IsVisible() && Countdown->IsVisible();
	}

	/** The server and clients synchronize through replicated game state only. */
	class FCheckSpider : public IAutomationLatentCommand
	{
	public:
		explicit FCheckSpider(FAutomationTestBase* InTest)
			: Test(InTest)
		{
		}

		virtual bool Update() override
		{
			if (GetCurrentRunTime() > 150.0)
			{
				Test->AddError(FString::Printf(TEXT("Loopback timeout after %d trades and %d purchases, lane %d, deploy %d, spider %d. %s"),
					Trades, Requests, bPlaced, bDeployed, bSawSpider, *Status));
				return true;
			}
			if (FinishAt > 0.0)
			{
				if (bDeployed && FApp::CanEverRender() && !bSavedImage && GetCurrentRunTime() >= FinishAt - 0.6)
				{
					bSavedImage = true;
					FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Automation/Progression/SpiderFire.png"), true, false);
				}
				return GetCurrentRunTime() >= FinishAt;
			}

			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (Context.WorldType != EWorldType::Game || !World || !World->HasBegunPlay() || !World->GetNetDriver() ||
					!World->GetMapName().EndsWith(TEXT("PVP_Resize_and_Design")))
				{
					continue;
				}
				const bool bDedicated = World->GetNetMode() == NM_DedicatedServer;
				const bool bHost = bDedicated || World->GetNetMode() == NM_ListenServer;
				if (bHost && (bDedicated != bDedicatedRun || bObserver))
				{
					Test->AddError(TEXT("Unexpected server mode in the loopback run"));
					return true;
				}
				if (!bWatchingStart)
				{
					if (AArenaGameState* Game = World->GetGameState<AArenaGameState>())
					{
						bWatchingStart = true;
						Game->WhenLocalPlayPhaseStarts(FSimpleDelegate::CreateLambda([Observed = StartNotifications]()
						{
							++*Observed;
						}));
					}
				}
				UNetDriver* Driver = World->GetNetDriver();
				const int32 ExpectedClients = bDedicated ? 2 : 1;
				UNetConnection* Connection = bHost && Driver->ClientConnections.Num() == ExpectedClients ?
					Driver->ClientConnections.Last().Get() : Driver->ServerConnection.Get();
				if (FApp::CanEverRender() && !bSawCountdown && *StartNotifications == 0 && CountdownVisible(World))
				{
					bSawCountdown = true;
					if (const AArenaGameState* Match = World->GetGameState<AArenaGameState>())
					{
						Test->AddInfo(FString::Printf(TEXT("Spawn gate countdown: %d seconds"), Match->GetPreparationSecondsRemaining()));
					}
					if (bHost && !Connection)
					{
						Test->AddInfo(TEXT("Visible start countdown before the remote player connected"));
						FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Automation/Progression/Warmup.png"), true, false);
					}
					else
					{
						Test->AddInfo(TEXT("Visible start countdown while connected"));
					}
				}
				if (!Connection)
				{
					return false;
				}
				if (Connection->LowLevelGetRemoteAddress(false) != TEXT("127.0.0.1") ||
					(bDedicated && Driver->ClientConnections[0]->LowLevelGetRemoteAddress(false) != TEXT("127.0.0.1")))
				{
					Test->AddError(TEXT("All game processes must use local loopback"));
					return true;
				}
				// The dedicated run connects the observing opponent first, then the purchasing client.
				auto* Local = Cast<AArenaPlayerController>(bDedicated ? Driver->ClientConnections[0]->PlayerController.Get() : World->GetFirstPlayerController());
				auto* Buyer = bHost ? Cast<AArenaPlayerController>(Connection->PlayerController) : Local;
				if (!Local || !Buyer || !Buyer->GetArenaPlayerState())
				{
					return false;
				}
				UArenaProgressionComponent* Shop = Buyer->GetArenaPlayerState()->GetProgression();
				const UArenaGamePhaseSubsystem* Phases = World->GetSubsystem<UArenaGamePhaseSubsystem>();
				const bool bPlaying = !bHost || (Phases && Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))));
				if (GetCurrentRunTime() >= ReportAt)
				{
					const FArenaProgressionSnapshot& Snapshot = Shop->GetSnapshot();
					Status = FString::Printf(TEXT("Playing %d, local %s, buyer %s, avatar %s, balance %d, owned %d, can shop %d, outside %d"),
						bPlaying, *GetNameSafe(Local->GetPawn()), *GetNameSafe(Buyer->GetPawn()), *GetNameSafe(Snapshot.Avatar),
						Snapshot.Balance, Snapshot.Owned.Num(), Shop->CanShop(), bOutside);
					if (Snapshot.Avatar)
					{
						Status += FString::Printf(TEXT(", distance to launch %.0f"), FVector::Dist2D(Snapshot.Avatar->GetActorLocation(), Launch));
					}
					Test->AddInfo(Status);
					ReportAt = GetCurrentRunTime() + 5.0;
				}
				// The server unlocks combat and purchases when spawn preparation ends.
				if (!bPlaying)
				{
					return false;
				}
				if (bDeployed || bPlaced || bObserver)
				{
					return Observe(World, Shop, bHost);
				}
				if (!Buyer->GetPawn() || !UArenaAbilitySystemComponent::CanUseCombatInput(Buyer->GetPawn()))
				{
					return false;
				}
				return bHost ? PlaceOpponents(Local, Buyer, Shop) : BuyAndDeploy(Buyer, Shop);
			}
			return false;
		}

	private:
		void CheckEnemyLoadout(UWorld* World, AArenaPlayerController* Local)
		{
			for (TActorIterator<AArenaCharacter> It(World); It; ++It)
			{
				const auto* ASC = It->GetArenaAbilitySystemComponent();
				const auto* Gear = It->FindComponentByClass<UArenaEquipmentManagerComponent>();
				if (!ASC || !It->GetPlayerState() || It->GetPlayerState() == Local->PlayerState || !Gear ||
					ASC->GetAvatarActor() != *It)
				{
					continue;
				}
				TSet<FName> Sockets;
				for (const auto* Instance : Gear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass()))
				{
					if (IsValid(Instance))
					{
						for (const AActor* Actor : Instance->GetSpawnedActors())
						{
							if (IsValid(Actor) && Actor->GetOwner() == *It && Actor->GetAttachParentActor() == *It && Actor->GetRootComponent())
							{
								Sockets.Add(Actor->GetRootComponent()->GetAttachSocketName());
							}
						}
					}
				}
				if (!Sockets.Contains(TEXT("Toss_l")) || !Sockets.Contains(TEXT("Toss_r")))
				{
					continue;
				}
				bSawEnemyLoadout = true;
				Test->TestTrue(TEXT("The enemy proxy has cosmetics without access to the other player's items or grants"),
					!UArenaShurikenItemInstance::Find(*It) && !UArenaTacticalGrenadeItemInstance::Find(*It) &&
					!ASC->GetActivatableAbilities().ContainsByPredicate([](const FGameplayAbilitySpec& Spec)
					{
						for (FGameplayTag Input : Spec.GetDynamicSpecSourceTags())
						{
							if (UInventoryFragment_LoadoutItemData::IsCombatInput(Input))
							{
								return true;
							}
						}
						return Spec.SourceObject.IsValid() && Spec.SourceObject->IsA<UArenaInventoryItemInstance>();
					}));
				Test->AddInfo(TEXT("Opponent observed two cosmetic attachments and no private item source"));
				return;
			}
		}

		bool PlaceOpponents(AArenaPlayerController* Host, AArenaPlayerController* Buyer, UArenaProgressionComponent* Shop)
		{
			auto* Target = Host->GetPawn<AArenaCharacter>();
			auto* Caster = Buyer->GetPawn<AArenaCharacter>();
			if (!Target || !Caster || !UArenaAbilitySystemComponent::CanUseCombatInput(Target))
			{
				return false;
			}
			const FArenaProgressionSnapshot& Wallet = Shop->GetSnapshot();
			if (Trades < 3)
			{
				if (Previous.Get() == Caster || (!bOutside && !Shop->CanShop()))
				{
					return false;
				}
				if (!bOutside)
				{
					Target->SetActorLocation(Target->GetActorLocation() + FVector::UpVector * 4500.0, false, nullptr, ETeleportType::TeleportPhysics);
					Caster->SetActorLocation(Caster->GetActorLocation() + FVector::UpVector * 4500.0, false, nullptr, ETeleportType::TeleportPhysics);
					bOutside = true;
				}
				UArenaAbilitySystemComponent* A = Target->GetArenaAbilitySystemComponent();
				UArenaAbilitySystemComponent* B = Caster->GetArenaAbilitySystemComponent();
				if (A->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity) || B->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity))
				{
					return false;
				}
				Test->TestFalse(TEXT("Leaving the chamber disables shopping before combat"), Shop->CanShop());
				Previous = Caster;
				bOutside = false;
				const auto* Health = UArenaHealthComponent::FindHealthComponent(Caster);
				if (!Test->TestTrue(TEXT("Character owns lethal damage"), Health && Health->SelfDestructEffect))
				{
					return true;
				}
				const UGameplayEffect* Lethal = GetDefault<UGameplayEffect>(Health->SelfDestructEffect);
				A->ApplyGameplayEffectSpecToTarget(FGameplayEffectSpec(Lethal, A->MakeEffectContext(), 1.0f), B);
				B->ApplyGameplayEffectSpecToTarget(FGameplayEffectSpec(Lethal, B->MakeEffectContext(), 1.0f), A);
				++Trades;
				Test->TestEqual(TEXT("Authoritative reward per exchange"), Wallet.Balance, Trades * 3);
				Test->AddInfo(FString::Printf(TEXT("Trade %d. Client account: %d"), Trades, Wallet.Balance));
				return false;
			}
			if (!Wallet.Owned.Contains(TEXT("SpiderFire")))
			{
				return false;
			}
			Test->TestTrue(TEXT("Two remote purchases used eight points"), Wallet.Balance == 1 && Wallet.Owned.Num() == 2 && Shop->CanShop());
			ArenaLobbyFlow::CheckGates(*Test, Caster, Buyer->GetArenaPlayerState()->GetTeamId(), true);
			// Use the clear diagonal of the center platform to see the chase after the assembly cue.
			Target->SetActorLocation(Launch + Lane, false, nullptr, ETeleportType::TeleportPhysics);
			Caster->SetActorLocation(Launch, false, nullptr, ETeleportType::TeleportPhysics);
			Opponent = Target;
			Victim = Host;
			InitialHealth = UArenaHealthComponent::FindHealthComponent(Target)->GetHealth();
			bPlaced = true;
			Test->AddInfo(TEXT("Placed the two opponents after remote purchase"));
			return false;
		}

		bool BuyAndDeploy(AArenaPlayerController* Buyer, UArenaProgressionComponent* Shop)
		{
			const FArenaProgressionSnapshot& Wallet = Shop->GetSnapshot();
			if (Shop->CanShop() && Wallet.Owned.Num() == Requests && Requests < 2 && Wallet.Balance == 9 - Requests * 4)
			{
				if (Requests == 0)
				{
					ArenaLobbyFlow::CheckGates(*Test, Buyer->GetPawn<AArenaCharacter>(), Buyer->GetArenaPlayerState()->GetTeamId(), true);
				}
				const FName Id = Requests == 0 ? TEXT("Spider") : TEXT("SpiderFire");
				Test->AddInfo(FString::Printf(TEXT("Remote purchase: %s, balance %d"), *Id.ToString(), Wallet.Balance));
				Shop->RequestPurchase(Id);
				++Requests;
				return false;
			}
			if (Shop->CanShop() || !Wallet.Owned.Contains(TEXT("SpiderFire")) ||
				FVector::Dist2D(Launch, Buyer->GetPawn()->GetActorLocation()) > 65.0)
			{
				return false;
			}
			Test->TestTrue(TEXT("Replicated wallet before deployment"), Requests == 2 && Wallet.Balance == 1 && Wallet.Owned.Num() == 2);
			Buyer->SetControlRotation(FRotator(-13, Lane.Rotation().Yaw, 0));
			if (AimAt < 0.0)
			{
				AimAt = GetCurrentRunTime();
			}
			// Wait for the respawn cue and the player's first replicated pose before capturing the chase.
			if (GetCurrentRunTime() - AimAt > 3.5)
			{
				const FGameplayTag Input = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Deploy"));
				Buyer->Input_AbilityInputTagPressed(Input);
				Buyer->Input_AbilityInputTagReleased(Input);
				bDeployed = true;
				Test->AddInfo(TEXT("Remote player activated Q"));
			}
			return false;
		}

		bool Observe(UWorld* World, UArenaProgressionComponent* Shop, bool bHost)
		{
			const UArenaDeploymentDefinitionData* Data = bObserver ?
				Shop->Resolve(EArenaTalentSlot::Deployment, {TEXT("Spider"), TEXT("SpiderFire")}).Deployment :
				Shop->Resolve(EArenaTalentSlot::Deployment).Deployment;
			if (!Data || !Data->DeployActor)
			{
				return false;
			}
			TActorIterator<AActor> Spider(World, Data->DeployActor);
			if (bObserver && Spider && !bSawEnemyLoadout)
			{
				CheckEnemyLoadout(World, CastChecked<AArenaPlayerController>(World->GetFirstPlayerController()));
			}
			if (!bSawSpider && Spider)
			{
				bSawSpider = true;
				Test->AddInfo(FString::Printf(TEXT("%s observed the purchased spider"), bHost ? TEXT("Server") : TEXT("Client")));
			}
			if (Spider && !bSawChase && FVector::Dist2D(Launch, Spider->GetActorLocation()) > 900.0f)
			{
				bSawChase = true;
				if (!bHost && FApp::CanEverRender())
				{
					FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Automation/Progression/Spider.png"), true, false);
				}
			}
			TActorIterator<AArenaGroundAreaEffect> Fire(World);
			const int32 FinalBalance = bObserver ? 10 : 3;
			if (!Fire || Fire->GetVisualCells().IsEmpty() || Shop->GetSnapshot().Balance < FinalBalance)
			{
				return false;
			}
			Test->TestEqual(TEXT("The production match start notification reached this peer once"), *StartNotifications, 1);
			if (FApp::CanEverRender())
			{
				const bool bCueInViewport = FindPreparationWidget(World) != nullptr;
				Test->AddInfo(FString::Printf(TEXT("Center countdown seen during warmup: %d, cue in viewport after remote purchases: %d, phase notifications: %d"),
					bSawCountdown, bCueInViewport, *StartNotifications));
				Test->TestFalse(TEXT("No stale countdown after remote purchases"), bCueInViewport);
			}
			Test->TestTrue(TEXT("A spider appeared before the new field"), bSawSpider);
			Test->TestTrue(TEXT("The spider crossed the lane on this peer"), bSawChase);
			if (bObserver)
			{
				Test->TestTrue(TEXT("Only the victim reward reaches the observing opponent"),
					bSawEnemyLoadout && Shop->GetSnapshot().Balance == 10 && Shop->GetSnapshot().Owned.IsEmpty());
			}
			else
			{
				Test->TestEqual(TEXT("The spider's elimination credits its summoner once"), Shop->GetSnapshot().Balance, 3);
				const auto* Player = Cast<AArenaPlayerState>(Shop->GetOwner());
				const auto* ASC = Player ? Player->GetArenaAbilitySystemComponent() : nullptr;
				Test->TestTrue(TEXT("The purchased deployment retains its cooldown"),
					ASC && ASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Deploy"))));
			}
			Test->TestTrue(TEXT("Spider left six seconds of circular fire"), Fire->GetSettings().Lifetime == 6.0f &&
				Fire->GetSettings().Radius == 300.0f && Fire->GetSettings().StripHalfWidth == 0.0f);
			Test->AddInfo(FString::Printf(TEXT("Replicated spider fire at %s"), *Fire->GetActorLocation().ToString()));
			if (bHost)
			{
				if (!Test->TestTrue(TEXT("The observing controller survives the elimination"), Victim.IsValid()))
				{
					return true;
				}
				Test->TestEqual(TEXT("The victim receives a single death reward"),
					Victim->GetArenaPlayerState()->GetProgression()->GetSnapshot().Balance, 10);
				Test->TestTrue(TEXT("The spider damages its opponent"), !Opponent.IsValid() ||
					UArenaHealthComponent::FindHealthComponent(Opponent.Get())->GetHealth() < InitialHealth);
			}
			// Leave the connection up long enough for both automation reports to capture the outcome.
			FinishAt = GetCurrentRunTime() + (bHost ? 4.0 : 1.5);
			return false;
		}

		FAutomationTestBase* Test;
		const FVector Launch = FVector(2575, -8725, 743);
		const FVector Lane = FVector(850, 1050, 0);
		TWeakObjectPtr<AArenaCharacter> Previous;
		TWeakObjectPtr<AArenaCharacter> Opponent;
		TWeakObjectPtr<AArenaPlayerController> Victim;
		const bool bDedicatedRun = FParse::Param(FCommandLine::Get(), TEXT("ArenaTalentDedicated"));
		const bool bObserver = bDedicatedRun && FParse::Param(FCommandLine::Get(), TEXT("ArenaTalentObserver"));
		bool bSawEnemyLoadout = false;
		int32 Trades = 0;
		int32 Requests = 0;
		bool bOutside = false;
		bool bPlaced = false;
		bool bDeployed = false;
		bool bWatchingStart = false;
		TSharedRef<int32> StartNotifications = MakeShared<int32>(0);
		bool bSawCountdown = false;
		bool bSawSpider = false;
		bool bSawChase = false;
		bool bSavedImage = false;
		float InitialHealth = 0.0f;
		FString Status = TEXT("Waiting for a local peer in the team arena");
		double ReportAt = 0.0;
		double AimAt = -1.0;
		double FinishAt = 0.0;
	};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FArenaProgressionProcessTest, "Arena.Progression.Loopback",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

void FArenaProgressionProcessTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	if (ArenaProgressionProcess::IsLoopbackRun())
	{
		const TCHAR* Scenario = FParse::Param(FCommandLine::Get(), TEXT("ArenaTalentDedicated")) ? TEXT("DedicatedSpiderFire") : TEXT("SpiderFire");
		Names.Add(Scenario);
		Commands.Add(Scenario);
	}
}

bool FArenaProgressionProcessTest::RunTest(const FString& Parameters)
{
	if (!ArenaProgressionProcess::IsLoopbackRun())
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(ArenaProgressionProcess::FCheckSpider(this));
	return true;
}

#endif
