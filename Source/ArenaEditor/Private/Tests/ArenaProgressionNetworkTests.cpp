// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Abilities/GameplayAbility.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_Dash.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Actor/ArenaGroundAreaEffect.h"
#include "ArenaGameplayTags.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Character/ArenaCharacter.h"
#include "CollisionQueryParams.h"
#include "Character/ArenaHealthComponent.h"
#include "CommonActionWidget.h"
#include "CommonButtonBase.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DynamicEntryBox.h"
#include "Components/Image.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Development/ArenaDeveloperSettings.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputSubsystems.h"
#include "Equipment/ArenaEquipmentDefinition.h"
#include "Equipment/ArenaEquipmentInstance.h"
#include "Equipment/ArenaEquipmentManagerComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GameplayEffect.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaGameState.h"
#include "GameState/ArenaLobbyGameState.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Input/ArenaInputConfig.h"
#include "InputAction.h"
#include "InputKeyEventArgs.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Inventory/ArenaShurikenItemInstance.h"
#include "Inventory/ArenaSkillSettings.h"
#include "Inventory/InventoryFragment_EquippableItem.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Inventory/InventoryFragment_QuickBarIcon.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "PlayInEditorDataTypes.h"
#include "Player/ArenaPlayerController.h"
#include "Player/ArenaPlayerState.h"
#include "Player/ArenaProgressionComponent.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "System/ArenaSystemStatics.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "Tests/ArenaProgressionTestTypes.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/ArenaConfirmationScreen.h"
#include "UI/Widget/ArenaCombatHint.h"
#include "UI/Widget/ArenaMatchFinaleWidget.h"
#include "UI/Widget/ArenaTalentScreen.h"
#include "UObject/UnrealType.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "Weapon/ArenaDeploymentDefinitionData.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Weapon/ArenaReturningShuriken.h"
#include "Weapon/ArenaTacticalGrenade.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"

namespace ArenaProgressionNetwork
{
	struct FFixture
	{
		explicit FFixture(bool bWaitForPlayers)
			: FullGameFlow(GetMutableDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE, bWaitForPlayers)
		{
		}

		// With fast PIE start the scoring Blueprint only sees the host and chooses the two-player goal.
		TGuardValue<bool> FullGameFlow;
		TArray<FNetDriverDefinition> Drivers = GEngine->NetDriverDefinitions;
		IConsoleVariable* Seamless = IConsoleManager::Get().FindConsoleVariable(TEXT("net.AllowPIESeamlessTravel"));
		int32 PreviousSeamless = Seamless->GetInt();

		~FFixture()
		{
			GEngine->NetDriverDefinitions = Drivers;
			Seamless->SetWithCurrentPriority(PreviousSeamless);
		}

		bool Finished() const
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

	template <typename T>
	T* Active(UWorld* World)
	{
		for (TObjectIterator<T> It; It; ++It)
		{
			if (It->GetWorld() == World && It->IsActivated())
			{
				return *It;
			}
		}
		return nullptr;
	}

	FGameplayTag TalentHintCue()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.UserMessage.TalentHint"));
	}

	template <typename T = UArenaProgressionHint>
	TArray<const T*> FindHintWidgets(const AArenaPlayerController* Local)
	{
		TArray<const T*> Widgets;
		for (TObjectIterator<T> It; It; ++It)
		{
			if (It->GetWorld() == Local->GetWorld() && It->GetOwningPlayer() == Local && It->IsInViewport())
			{
				Widgets.Add(*It);
			}
		}
		return Widgets;
	}

	const UArenaProgressionHint* FindVisibleTalentPanel(const AArenaPlayerController* Local)
	{
		const auto Widgets = FindHintWidgets(Local);
		return Widgets.Num() == 1 && Widgets[0]->IsVisible() ? Widgets[0] : nullptr;
	}

	const UTextBlock* FindChargeText(const AArenaPlayerController* Local)
	{
		const auto* Panel = FindVisibleTalentPanel(Local);
		return Panel ? Cast<UTextBlock>(Panel->GetWidgetFromName(TEXT("ChargeText"))) : nullptr;
	}

	bool ShowsCharge(const AArenaPlayerController* Local, int32 Balance)
	{
		const auto* Label = FindChargeText(Local);
		const auto Expected = FText::Format(NSLOCTEXT("ArenaTalentScreen", "BalanceOnly", "Charge  {0}"), FText::AsNumber(Balance));
		return Label && Label->GetText().EqualTo(Expected);
	}

	const UTextBlock* FindCombatAction(const AArenaPlayerController* Local)
	{
		const UTextBlock* Result = nullptr;
		for (const auto* Widget : FindHintWidgets<UArenaCombatHint>(Local))
		{
			if (Widget->IsVisible() && !Widget->IsA<UArenaProgressionHint>())
			{
				if (Result)
				{
					return nullptr;
				}
				Result = Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("CombatText")));
			}
		}
		return Result;
	}

	bool ShowsTalentShortcut(const AArenaPlayerController* Local, const FKey& Key)
	{
		const auto* Panel = FindVisibleTalentPanel(Local);
		const auto* Shortcut = Panel ? Panel->GetWidgetFromName(TEXT("Shortcut")) : nullptr;
		if (!Shortcut || !Shortcut->IsVisible())
		{
			return false;
		}
		const auto* Action = Cast<UTextBlock>(Panel->GetWidgetFromName(TEXT("ActionText")));
		const auto* KeyText = Cast<UTextBlock>(Panel->GetWidgetFromName(TEXT("KeyText")));
		const auto* KeyChoice = Cast<UWidgetSwitcher>(Panel->GetWidgetFromName(TEXT("KeyChoice")));
		const auto* Icon = Cast<UCommonActionWidget>(Panel->GetWidgetFromName(TEXT("InputActionWidget")));
		return Action && Action->GetText().EqualTo(NSLOCTEXT("ArenaTalentScreen", "TalentShortcut", "Open talents")) &&
			KeyText && KeyText->GetText().EqualTo(Key.GetDisplayName(false)) && KeyChoice &&
			(Key == EKeys::H ? KeyChoice->GetActiveWidgetIndex() == 0 && Icon && Icon->GetIcon().GetResourceObject() :
				KeyChoice->GetActiveWidgetIndex() == 1);
	}

	int32 CountInputs(const UAbilitySystemComponent* ASC, FName Input)
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Input);
		int32 Count = 0;
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			if (!Spec.PendingRemove && Spec.GetDynamicSpecSourceTags().HasTagExact(Tag))
			{
				++Count;
			}
		}
		return Count;
	}

	bool HasCurrentGrenades(const AArenaPlayerController* PC, const UArenaProgressionComponent* Shop)
	{
		const auto* Inventory = PC->FindComponentByClass<UArenaInventoryManagerComponent>();
		if (!Inventory)
		{
			return false;
		}
		for (EArenaTalentSlot Slot : {EArenaTalentSlot::Primary, EArenaTalentSlot::Secondary})
		{
			const FArenaTalentBuild Build = Shop->Resolve(Slot);
			int32 Matches = 0;
			for (const auto* Item : Inventory->GetAllItems())
			{
				if (Item && Build.Grenade && Item->GetItemDef() == Build.Item && Item->GetCurrentGrenadeDef() == Build.Grenade)
				{
					++Matches;
				}
			}
			if (Matches != 1)
			{
				return false;
			}
		}
		return true;
	}

	bool HasStartingGrants(AArenaPlayerController* Controller)
	{
		const auto* Inventory = Controller->FindComponentByClass<UArenaInventoryManagerComponent>();
		const auto* ASC = Controller->GetArenaAbilitySystemComponent();
		return ASC && ASC->GetAvatarActor() == Controller->GetPawn() && Inventory && Inventory->GetAllItems().Num() == 2 &&
			Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade) &&
			Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade) &&
			CountInputs(ASC, TEXT("InputTag.Grenade.Primary")) == 1 && CountInputs(ASC, TEXT("InputTag.Grenade.Special")) == 1 &&
			CountInputs(ASC, TEXT("InputTag.Mobility")) == 0 && CountInputs(ASC, TEXT("InputTag.Deploy")) == 0;
	}

	bool IsTalentTreeActive(const UAbilitySystemComponent* ASC)
	{
		const FGameplayTag Input = FGameplayTag::RequestGameplayTag(TEXT("InputTag.OpenLoadoutMenu"));
		return ASC->GetActivatableAbilities().ContainsByPredicate([Input](const FGameplayAbilitySpec& Spec)
		{
			return !Spec.PendingRemove && Spec.IsActive() && Spec.GetDynamicSpecSourceTags().HasTagExact(Input);
		});
	}

	void Eliminate(UAbilitySystemComponent* Source, UAbilitySystemComponent* Target)
	{
		const auto* Health = UArenaHealthComponent::FindHealthComponent(Target->GetAvatarActor());
		if (!ensure(Health && Health->SelfDestructEffect))
		{
			return;
		}
		const UGameplayEffect* Damage = GetDefault<UGameplayEffect>(Health->SelfDestructEffect);
		FGameplayEffectSpec Spec(Damage, Source->MakeEffectContext(), 1.0f);
		Source->ApplyGameplayEffectSpecToTarget(Spec, Target);
	}

	void Press(AArenaPlayerController* PC, FName Name)
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Name);
		PC->Input_AbilityInputTagPressed(Tag);
		PC->Input_AbilityInputTagReleased(Tag);
	}

	/** A real assist and a real direct hit in the production map with two client connections. */
	class FCheckAttribution : public IAutomationLatentCommand
	{
	public:
		explicit FCheckAttribution(FAutomationTestBase* InTest)
			: Test(InTest)
		{
		}

		virtual bool Update() override
		{
			if (GetCurrentRunTime() > 75.0)
			{
				Test->AddError(FString::Printf(TEXT("Three-player attribution timed out in phase %d"), Phase));
				return true;
			}
			UWorld* Server = nullptr;
			TArray<UWorld*> Clients;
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
						Clients.Add(World);
					}
				}
			}
			if (!Server || Clients.Num() != 2)
			{
				return false;
			}

			if (Phase == 0)
			{
				TArray<AArenaPlayerState*> Players;
				for (FConstPlayerControllerIterator It = Server->GetPlayerControllerIterator(); It; ++It)
				{
					AArenaPlayerController* Controller = Cast<AArenaPlayerController>(It->Get());
					AArenaPlayerState* State = Controller ? Controller->GetArenaPlayerState() : nullptr;
					if (State && UArenaAbilitySystemComponent::CanUseCombatInput(Controller->GetPawn()))
					{
						Players.Add(State);
					}
				}
				if (Players.Num() != 3)
				{
					return false;
				}
				const UArenaTeamSubsystem* Teams = Server->GetSubsystem<UArenaTeamSubsystem>();
				for (int32 Index = 0; Index < Players.Num(); ++Index)
				{
					auto* Attacker = Players[Index];
					auto* Ally = Players[(Index + 1) % 3];
					auto* Target = Players[(Index + 2) % 3];
					if (Teams->CompareTeams(Attacker, Ally) == EArenaTeamComparison::OnSameTeam &&
						Teams->CompareTeams(Attacker, Target) == EArenaTeamComparison::DifferentTeams)
					{
						Killer = Attacker;
						Assistant = Ally;
						Victim = Target;
						break;
					}
				}
				if (!Victim.IsValid())
				{
					return false;
				}
				for (auto* Player : Players)
				{
					AArenaCharacter* Pawn = Player->GetProgression()->GetSnapshot().Avatar;
					const double Distance = Player == Killer.Get() ? 0.0 : (Player == Assistant.Get() ? 450.0 : 950.0);
					Pawn->SetActorLocation(Origin + FVector(Distance, 0, 0), false, nullptr, ETeleportType::TeleportPhysics);
					Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
					Pawn->GetCharacterMovement()->StopMovementImmediately();
				}
				++Phase;
				return false;
			}

			if (!Killer.IsValid() || !Assistant.IsValid() || !Victim.IsValid())
			{
				Test->AddError(TEXT("Lost a player state during the attribution check"));
				return true;
			}
			auto* ShooterShop = Killer->GetProgression();
			auto* AllyShop = Assistant->GetProgression();
			auto* TargetShop = Victim->GetProgression();
			if (Phase == 1)
			{
				for (auto* State : {Killer.Get(), Assistant.Get(), Victim.Get()})
				{
					if (State->GetArenaAbilitySystemComponent()->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity))
					{
						return false;
					}
				}
				const UArenaGrenadeDefinitionData* Contact = ShooterShop->Resolve(
					EArenaTalentSlot::Primary, {TEXT("Recall1")}).Grenade;
				const UGameplayEffect* Damage = GetDefault<UGameplayEffect>(Contact->DirectHitGameplayEffect);
				UAbilitySystemComponent* Source = Assistant->GetArenaAbilitySystemComponent();
				FGameplayEffectSpec Chip(Damage, Source->MakeEffectContext(), 1.0f);
				Chip.AddDynamicAssetTag(ArenaGameplayTags::DamageType_Grenade_DirectHit);
				Source->ApplyGameplayEffectSpecToTarget(Chip, Victim->GetArenaAbilitySystemComponent());
				Test->TestEqual(TEXT("Actual assist damage before the killing projectile"),
					UArenaHealthComponent::FindHealthComponent(TargetShop->GetSnapshot().Avatar)->GetHealth(), 50.0f);
				AArenaCharacter* Shooter = ShooterShop->GetSnapshot().Avatar;
				const FTransform Shot(FRotator::ZeroRotator, Shooter->GetActorLocation() + FVector(90, 0, 0));
				AArenaGrenadeBase* Blade = UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(Server, Shot,
					ShooterShop->Resolve(EArenaTalentSlot::Primary).Grenade, Killer.Get(), Shooter);
				Test->TestNotNull(TEXT("Real initial impact blade launched"), Blade);
				++Phase;
				return false;
			}

			if (Phase == 2)
			{
				if (TargetShop->GetSnapshot().Balance == 0)
				{
					return false;
				}
				const FGameplayTag DirectHit = FGameplayTag::RequestGameplayTag(TEXT("Score.DirectHit"));
				Test->TestEqual(TEXT("A nonlethal direct hit counts without a kill"), Assistant->GetStatTagStackCount(DirectHit), 1);
				Test->TestEqual(TEXT("The direct blade hit counts once, excluding the teammate and explosion"), Killer->GetStatTagStackCount(DirectHit), 1);
				Test->TestEqual(TEXT("Only the lethal projectile gets the kill"), ShooterShop->GetSnapshot().Balance, 2);
				Test->TestEqual(TEXT("Assist does not earn points"), AllyShop->GetSnapshot().Balance, 0);
				Test->TestEqual(TEXT("Only one normal victim point"), TargetShop->GetSnapshot().Balance, 1);
				Test->TestEqual(TEXT("Friendly player in the flight path is unharmed"),
					UArenaHealthComponent::FindHealthComponent(AllyShop->GetSnapshot().Avatar)->GetHealth(), 100.0f);
				++Phase;
			}
			if (!TargetShop->CanShop())
			{
				return false;
			}
			for (UWorld* Client : Clients)
			{
				APlayerController* Controller = Client->GetFirstPlayerController();
				AArenaPlayerState* Own = Controller ? Controller->GetPlayerState<AArenaPlayerState>() : nullptr;
				if (!Own || !Own->GetProgression()->GetDefinition() || !Client->GetGameState())
				{
					return false;
				}
				const bool bVictim = Own->GetPlayerId() == Victim->GetPlayerId();
				const int32 Expected = bVictim ? 1 : (Own->GetPlayerId() == Killer->GetPlayerId() ? 2 : 0);
				if (Own->GetProgression()->GetSnapshot().Balance != Expected || Own->GetProgression()->CanShop() != bVictim)
				{
					return false;
				}
				int32 Others = 0;
				for (const APlayerState* Other : Client->GetGameState()->PlayerArray)
				{
					if (const auto* OtherPlayer = Cast<AArenaPlayerState>(Other); OtherPlayer && OtherPlayer != Own)
					{
						const auto& Account = OtherPlayer->GetProgression()->GetSnapshot();
						Test->TestTrue(TEXT("A remote wallet was never sent to this client"),
							!Account.Avatar && Account.Revision == 0 && Account.Balance == 0 && Account.Owned.IsEmpty() &&
							Account.SlotBindings.IsEmpty());
						++Others;
					}
				}
				Test->TestEqual(TEXT("Both other players are visible"), Others, 2);
			}

			// Apply the same lethal effect to an ally and then to its owner through the live scoring component.
			const FGameplayTag FriendlyKill = FGameplayTag::RequestGameplayTag(TEXT("Score.FriendlyKill"));
			const FGameplayTag Death = FGameplayTag::RequestGameplayTag(TEXT("Score.Death"));
			UAbilitySystemComponent* Source = Killer->GetArenaAbilitySystemComponent();
			Test->TestEqual(TEXT("No friendly kill for the enemy hit"), Killer->GetStatTagStackCount(FriendlyKill), 0);
			Eliminate(Source, Assistant->GetArenaAbilitySystemComponent());
			Test->TestEqual(TEXT("The teammate actually died"), Assistant->GetStatTagStackCount(Death), 1);
			Test->TestEqual(TEXT("A teammate death credits one friendly kill"), Killer->GetStatTagStackCount(FriendlyKill), 1);
			Eliminate(Source, Source);
			Test->TestEqual(TEXT("Self elimination still counts as a death"), Killer->GetStatTagStackCount(Death), 1);
			Test->TestEqual(TEXT("Self elimination is not a second team kill"), Killer->GetStatTagStackCount(FriendlyKill), 1);
			Test->TestEqual(TEXT("Neither elimination counts as another enemy kill"),
				Killer->GetStatTagStackCount(FGameplayTag::RequestGameplayTag(TEXT("Score.Elimination"))), 1);
			return true;
		}

	private:
		FAutomationTestBase* Test;
		int32 Phase = 0;
		const FVector Origin = FVector(3000, -8200, 8500);
		TWeakObjectPtr<AArenaPlayerState> Killer;
		TWeakObjectPtr<AArenaPlayerState> Assistant;
		TWeakObjectPtr<AArenaPlayerState> Victim;
	};

	// Match the host by replicated PlayerState identity, never by the order of pawns in either world.
	AArenaCharacter* FindHostProxy(UWorld* Client, int32 HostId)
	{
		const auto* Game = Client->GetGameState();
		if (Game)
		{
			for (const auto& State : Game->PlayerArray)
			{
				if (IsValid(State) && State->GetPlayerId() == HostId)
				{
					auto* Proxy = State->GetPawn<AArenaCharacter>();
					if (IsValid(Proxy) && Proxy->GetLocalRole() == ROLE_SimulatedProxy && Proxy->GetPlayerState() == State)
					{
						return Proxy;
					}
				}
			}
		}
		return nullptr;
	}

	bool HasGrenadeAttachments(AArenaCharacter* Character, const UArenaInventoryManagerComponent* HostInventory, FString& Details)
	{
		const auto* Gear = IsValid(Character) ? Character->FindComponentByClass<UArenaEquipmentManagerComponent>() : nullptr;
		const auto* Mesh = IsValid(Character) ? Character->GetDisplayMesh() : nullptr;
		Details = FString::Printf(TEXT("pawn=%s gear=%s mesh=%s"), *GetNameSafe(Character), *GetNameSafe(Gear), *GetNameSafe(Mesh));
		if (!IsValid(HostInventory) || !IsValid(Gear) || !IsValid(Mesh))
		{
			return false;
		}

		const auto Instances = Gear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass());
		Details += FString::Printf(TEXT(" entries=%d"), Instances.Num());
		TArray<FName> Sockets;
		for (const auto* Instance : Instances)
		{
			if (!IsValid(Instance))
			{
				continue;
			}
			for (const AActor* Actor : Instance->GetSpawnedActors())
			{
				const USceneComponent* Root = IsValid(Actor) ? Actor->GetRootComponent() : nullptr;
				const FName Socket = Root ? Root->GetAttachSocketName() : NAME_None;
				Details += FString::Printf(TEXT(" [%s owner=%s parent=%s.%s socket=%s exists=%d]"),
					*GetNameSafe(Actor), *GetNameSafe(Root ? Actor->GetOwner() : nullptr),
					*GetNameSafe(Root ? Actor->GetAttachParentActor() : nullptr), *GetNameSafe(Root ? Root->GetAttachParent() : nullptr), *Socket.ToString(),
					Mesh->DoesSocketExist(Socket));
				if (!Root || Actor->GetOwner() != Character || Actor->GetAttachParentActor() != Character || Root->GetAttachParent() != Mesh ||
					(Socket != TEXT("Toss_r") && Socket != TEXT("Toss_l")) || !Mesh->DoesSocketExist(Socket))
				{
					continue;
				}
				const auto* Item = HostInventory->FindItemForCooldownSlot(Socket == TEXT("Toss_l") ? TAG_GrenadeSlot_1 : TAG_GrenadeSlot_2);
				const auto* Fragment = Item ? Item->FindFragmentByClass<UInventoryFragment_EquippableItem>() : nullptr;
				const auto* Definition = Fragment ? Fragment->EquipmentDefinition.GetDefaultObject() : nullptr;
				if (Definition && Definition->ActorsToSpawn.ContainsByPredicate([Actor, Socket](const FArenaEquipmentActorToSpawn& Expected)
				{
					return Expected.AttachSocket == Socket && Expected.ActorToSpawn.Get() == Actor->GetClass();
				}))
				{
					Sockets.Add(Socket);
				}
			}
		}
		return Sockets.Num() == 2 && Sockets.Contains(TEXT("Toss_l")) && Sockets.Contains(TEXT("Toss_r"));
	}

	enum class EMatchScenario
	{
		Room,
		Cards,
		MenuBinding,
		GrenadePortal,
		LateGrenade,
		InventoryCommands,
		DedicatedCommands,
		DelayedPassive,
		Upgrades,
		Attribution,
		FullKit
	};

	class FCheckMatch : public IAutomationLatentCommand
	{
	public:
		FCheckMatch(FAutomationTestBase* InTest, EMatchScenario Scenario)
			: Test(InTest)
			, bUpgrades(Scenario == EMatchScenario::Upgrades || Scenario == EMatchScenario::FullKit)
			, MatchScenario(Scenario)
			, bDelayedPassive(Scenario == EMatchScenario::DelayedPassive)
			, bCommands(Scenario == EMatchScenario::InventoryCommands || Scenario == EMatchScenario::DedicatedCommands)
			, bDedicated(Scenario == EMatchScenario::DedicatedCommands)
			, bFullKit(Scenario == EMatchScenario::FullKit)
		{
		}

		virtual ~FCheckMatch()
		{
			RestoreMenuBinding();
			if (ObservedShop.IsValid())
			{
				ObservedShop->OnPurchaseCompleted.Remove(PurchaseHook);
			}
		}

		virtual bool Update() override
		{
			if (GetCurrentRunTime() - Since > (Stage == 0 || Stage == 16 || Stage == 33 || Stage == 34 ? 90.0 : 22.0))
			{
				Test->AddError(FString::Printf(TEXT("TDM network progression timed out in stage %d. %s"), Stage, *Status));
				return true;
			}
			UWorld* Server = nullptr;
			UWorld* Client = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (Context.WorldType == EWorldType::PIE && World && World->HasBegunPlay())
				{
					if (World->GetNetMode() == (bDedicated ? NM_DedicatedServer : NM_ListenServer))
					{
						Server = World;
					}
					else if (World->GetNetMode() == NM_Client)
					{
						Client = World;
					}
				}
			}
			if (!Server || !Client)
			{
				Status = TEXT("Waiting for both worlds");
				return false;
			}

			if (bUpgrades && Stage == 33)
			{
				const AArenaGameState* Match = Client->GetGameState<AArenaGameState>();
				if (!bCheckedHighlights && Match && Match->GetMatchFinaleStage() == EArenaMatchFinaleStage::NextMatch
					&& Match->GetMatchFinaleStageElapsedSeconds() >= 2.0f)
				{
					int32 Screens = 0;
					for (TObjectIterator<UArenaMatchFinaleWidget> It; It; ++It)
					{
						if ((It->GetWorld() == Client || It->GetWorld() == Server) && It->IsInViewport())
						{
							++Screens;
							const UWidgetSwitcher* Pages = Cast<UWidgetSwitcher>(It->GetWidgetFromName(TEXT("ReportPages")));
							const UTextBlock* Leader = Cast<UTextBlock>(It->GetWidgetFromName(TEXT("KillsLeaderCount")));
							const UWidget* LocalBadge = It->GetWidgetFromName(TEXT("KillsFirstYouBadge"));
							Test->TestTrue(TEXT("Only the winning player sees their own marker on the kill record"),
								LocalBadge && LocalBadge->IsVisible() == (It->GetWorld() == Client));
							Test->TestTrue(TEXT("Both teams see the highlights page with the winning kill"),
								Pages && Pages->GetActiveWidgetIndex() == 1 && Leader && Leader->GetText().EqualTo(FText::AsNumber(10)));
						}
					}
					Test->TestEqual(TEXT("Both teams see the match report"), Screens, 2);
					Capture(Client, TEXT("Highlights"));
					bCheckedHighlights = true;
				}

				// Follow the real score victory through the lobby before checking the next loadout.
				AArenaLobbyGameState* Lobby = Server->GetGameState<AArenaLobbyGameState>();
				AArenaLobbyGameState* GuestLobby = Client->GetGameState<AArenaLobbyGameState>();
				AArenaLobbyGameMode* Mode = Server->GetAuthGameMode<AArenaLobbyGameMode>();
				APlayerController* Controller = Client->GetFirstPlayerController();
				AArenaPlayerState* Guest = Controller ? Controller->GetPlayerState<AArenaPlayerState>() : nullptr;
				if (!Lobby || !GuestLobby || !Mode || !GuestLobby->HasLobbySlot(Guest) || !Lobby->GetHostPlayerState()
					|| Lobby->GetOccupiedSeatCount() != 2 || GuestLobby->GetOccupiedSeatCount() != 2)
				{
					return false;
				}
				if (!bRequestedRematch)
				{
					Test->TestTrue(TEXT("Highlights are shown before returning to the lobby"), bCheckedHighlights);
					Test->TestFalse(TEXT("The rematch requires fresh readiness"), Lobby->AreAllPlayersReady() || GuestLobby->IsPlayerReady(Guest));
					Guest->RequestLobbyReady(true);
					bRequestedRematch = true;
				}
				if (Lobby->AreAllPlayersReady())
				{
					if (!Test->TestTrue(TEXT("The host starts another match in the same room"),
						Mode->TryStartGame(Lobby->GetHostPlayerState()->GetPlayerController())))
					{
						return true;
					}
					Next(34);
				}
				return false;
			}

			AArenaPlayerController* Host = Cast<AArenaPlayerController>(Server->GetFirstPlayerController());
			AArenaPlayerController* Remote = nullptr;
			const UArenaTeamSubsystem* Teams = Server->GetSubsystem<UArenaTeamSubsystem>();
			for (FConstPlayerControllerIterator It = Server->GetPlayerControllerIterator(); It; ++It)
			{
				if (It->IsValid() && !It->Get()->IsLocalController())
				{
					AArenaPlayerController* Candidate = Cast<AArenaPlayerController>(It->Get());
					if (Candidate && (!bFullKit || (Host && Teams &&
						Teams->CompareTeams(Host, Candidate) == EArenaTeamComparison::DifferentTeams)))
					{
						Remote = Candidate;
						break;
					}
				}
			}
			if (bFullKit || bDedicated)
			{
				const UArenaGamePhaseSubsystem* Phases = Server->GetSubsystem<UArenaGamePhaseSubsystem>();
				if (Phases && Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.PostGame"))))
				{
					Test->AddError(TEXT("The match ended before the combat checks completed"));
					return true;
				}
				if (!Remote || !Remote->GetArenaPlayerState() || !Server->GetGameState() || Server->GetGameState()->PlayerArray.Num() != (bDedicated ? 2 : 3) ||
					!Phases || !Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))))
				{
					return false;
				}
				const int32 PlayerId = Remote->GetArenaPlayerState()->GetPlayerId();
				Client = nullptr;
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					UWorld* World = Context.World();
					if (Context.WorldType == EWorldType::PIE && World && World->HasBegunPlay() && World->GetNetMode() == NM_Client)
					{
						const APlayerController* PC = World->GetFirstPlayerController();
						const AArenaPlayerState* PS = PC ? PC->GetPlayerState<AArenaPlayerState>() : nullptr;
						if (PS && PS->GetPlayerId() == PlayerId)
						{
							Client = World;
							break;
						}
					}
				}
			}
			AArenaPlayerController* Local = Client ? Cast<AArenaPlayerController>(Client->GetFirstPlayerController()) : nullptr;
			if (!Host || !Remote || !Local || !Host->GetArenaPlayerState() || !Local->GetArenaPlayerState() || !Remote->GetArenaPlayerState())
			{
				Status = TEXT("Waiting for controllers and player states");
				return false;
			}
			if (bCommands)
			{
				if (Remote->GetArenaPlayerState()->GetPlayerId() != Local->GetArenaPlayerState()->GetPlayerId() || PrepareWindow(Client))
				{
					return false;
				}
				return CheckInventoryCommands(Remote, Local);
			}
			if (bDelayedPassive)
			{
				return CheckDelayedPassive(Remote, Local);
			}
			auto* ServerShop = Remote->GetArenaPlayerState()->GetProgression();
			auto* ClientShop = Local->GetArenaPlayerState()->GetProgression();
			auto* HostShop = Host->GetArenaPlayerState()->GetProgression();
			// During seamless travel a controller can still point to the state losing its components.
			if (!IsValid(ServerShop) || !IsValid(ClientShop) || !IsValid(HostShop))
			{
				Status = TEXT("Waiting for progression components on the current player states");
				return false;
			}
			const FArenaProgressionSnapshot& Owner = ClientShop->GetSnapshot();
			const FArenaProgressionSnapshot& Authority = ServerShop->GetSnapshot();
			auto* RemoteASC = Remote->GetArenaAbilitySystemComponent();
			auto* HostASC = Host->GetArenaAbilitySystemComponent();
			auto* Pawn = Remote->GetPawn<AArenaCharacter>();
			auto* Other = Host->GetPawn<AArenaCharacter>();
			Status = FString::Printf(TEXT("Host %s, remote %s, owner %s, server %d/%d, client %d/%d, tree %s"),
				*GetNameSafe(Other), *GetNameSafe(Pawn), *GetNameSafe(Owner.Avatar), Authority.Balance, ServerShop->CanShop(),
				Owner.Balance, ClientShop->CanShop(), *GetNameSafe(ClientShop->GetDefinition()));
			if (bUpgrades && (Stage == 13 || Stage == 14) && Pawn && Owner.Avatar)
			{
				Status += FString::Printf(TEXT(", server offset %s, client offset %s"),
					*(Pawn->GetActorLocation() - RollStart).ToString(), *(Owner.Avatar->GetActorLocation() - RollStart).ToString());
			}
			if (GetCurrentRunTime() > NextReport)
			{
				Test->AddInfo(FString::Printf(TEXT("Match step %d. %s"), Stage, *Status));
				NextReport = GetCurrentRunTime() + 8.0;
			}
			const UArenaAbilitySystemComponent* LocalASC = Local->GetArenaAbilitySystemComponent();
			if (!ServerShop->GetDefinition() || !ClientShop->GetDefinition() || !RemoteASC || !HostASC || !LocalASC)
			{
				return false;
			}
			const bool bReady = Pawn && Other && Authority.Avatar == Pawn && Owner.Avatar && Owner.Avatar == Local->GetPawn() &&
				(UArenaAbilitySystemComponent::CanUseCombatInput(Owner.Avatar) || (IsTalentTreeActive(LocalASC) && ClientShop->CanShop())) &&
				UArenaAbilitySystemComponent::CanUseCombatInput(Pawn) && UArenaAbilitySystemComponent::CanUseCombatInput(Other);
			const double Wait = GetCurrentRunTime() - Since;
			if (bReady && PrepareWindow(Client))
			{
				return false;
			}

			if (MatchScenario == EMatchScenario::GrenadePortal)
			{
				return bReady && CheckGrenadePortal(Host, Local, Wait);
			}
			if (MatchScenario == EMatchScenario::LateGrenade)
			{
				return bReady && CheckLateGrenade(Host, Remote, Local, Wait);
			}
			if (MatchScenario == EMatchScenario::MenuBinding)
			{
				return bReady && ClientShop->CanShop() && CheckMenuBinding(Local, ClientShop->GetDefinition(), Wait);
			}
			if (MatchScenario == EMatchScenario::Cards)
			{
				return bReady && CheckCardLifecycle(Host, Remote, Local, Wait);
			}
			if (bUpgrades)
			{
				return CheckUpgrades(Host, Remote, Local, bReady, Wait);
			}

			const auto* RemoteInventory = Remote->FindComponentByClass<UArenaInventoryManagerComponent>();
			const auto* LocalInventory = Local->FindComponentByClass<UArenaInventoryManagerComponent>();
			if (!IsValid(RemoteInventory) || !IsValid(LocalInventory))
			{
				Status += TEXT(" waiting for server and owning client inventories");
				return false;
			}
			const FGameplayTag ShopTag = ArenaGameplayTags::Gameplay_Progression_CanShop;
			const FGameplayTag HintCue = TalentHintCue();
			const FGameplayTag MenuOpen = ArenaGameplayTags::Ability_Type_Interface_OpenTalentTree;
			const bool bChamberTags = RemoteASC->HasMatchingGameplayTag(ShopTag) && RemoteASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity) &&
				LocalASC->HasMatchingGameplayTag(ShopTag) && LocalASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity);
			if (bMenuKeyDown)
			{
				SetMenuKey(Local, IE_Released);
			}
			switch (Stage)
			{
			case 0:
				{
					if (!bReady || !bChamberTags || !ServerShop->CanShop() || !ClientShop->CanShop())
					{
						return false;
					}
					// The client can receive the replicated list before either spawned actor reference resolves.
					const int32 HostId = Host->GetArenaPlayerState()->GetPlayerId();
					const auto* HostInventory = Host->FindComponentByClass<UArenaInventoryManagerComponent>();
					auto* Proxy = FindHostProxy(Client, HostId);
					auto* Gear = Pawn->FindComponentByClass<UArenaEquipmentManagerComponent>();
					FString ServerAttachments;
					FString ClientAttachments;
					const bool bServerAttached = HasGrenadeAttachments(Other, HostInventory, ServerAttachments);
					const bool bClientAttached = HasGrenadeAttachments(Proxy, HostInventory, ClientAttachments);
					const FString Attachments = FString::Printf(TEXT("Host id=%d inventory=%s server {%s} client {%s} remote gear=%s"),
						HostId, *GetNameSafe(HostInventory), *ServerAttachments, *ClientAttachments, *GetNameSafe(Gear));
					if (LastAttachments != Attachments)
					{
						Test->AddInfo(FString::Printf(TEXT("Attachments at %.3fs. %s"), Wait, *Attachments));
						LastAttachments = Attachments;
					}
					if (!bServerAttached || !bClientAttached || !IsValid(Gear))
					{
						Status += TEXT(" ") + Attachments;
						if (CheckingAttachmentsSince < 0.0)
						{
							CheckingAttachmentsSince = Wait;
						}
						if (Wait - CheckingAttachmentsSince > 10.0)
						{
							Test->AddError(TEXT("Timed out waiting for both host grenade attachments. ") + Status);
							return true;
						}
						return false;
					}
					Test->TestTrue(TEXT("The host has both grenade cosmetics on its display mesh"), bServerAttached);
					Test->TestTrue(TEXT("The other player's two cosmetic attachments replicate to this client"), bClientAttached);
					Test->TestNull(TEXT("Simulated proxies cannot look up another player's volley"), UArenaShurikenItemInstance::Find(Proxy));
					Test->AddInfo(FString::Printf(TEXT("Actual TDM room start %s / %s"), *Pawn->GetActorLocation().ToString(), *Other->GetActorLocation().ToString()));
					Test->TestTrue(TEXT("Production teams are enemies"), Teams && Teams->CompareTeams(Pawn, Other) == EArenaTeamComparison::DifferentTeams);
					Test->TestTrue(TEXT("Opening balance is zero"), Authority.Balance == 0 && Owner.Balance == 0 && HostShop->GetSnapshot().Balance == 0);
					Test->TestTrue(TEXT("First spawn allows the menu without a death"),
						ServerShop->CanOpenTalentTree() && ClientShop->CanOpenTalentTree());
					CheckChamberEffect(RemoteASC);
					Test->TestFalse(TEXT("Team deathmatch has no training charge"), ServerShop->AddTrainingCharge(35));
					Test->TestTrue(TEXT("Server and owner share defaults and have both current item definitions"),
						ServerShop->GetDefinition() == ClientShop->GetDefinition() &&
						HasCurrentGrenades(Remote, ServerShop) && HasCurrentGrenades(Local, ClientShop));
					Test->TestFalse(TEXT("Chamber cannot grant training access"), ServerShop->HasTrainingAccess() || ClientShop->HasTrainingAccess());
					Test->TestEqual(TEXT("One primary"), CountInputs(RemoteASC, TEXT("InputTag.Grenade.Primary")), 1);
					Test->TestEqual(TEXT("One secondary"), CountInputs(RemoteASC, TEXT("InputTag.Grenade.Special")), 1);
					Test->TestEqual(TEXT("No starting movement"), CountInputs(RemoteASC, TEXT("InputTag.Mobility")), 0);
					Test->TestEqual(TEXT("No starting summon"), CountInputs(RemoteASC, TEXT("InputTag.Deploy")), 0);
					Test->TestEqual(TEXT("Server grants H once"), CountInputs(RemoteASC, TEXT("InputTag.OpenLoadoutMenu")), 1);
					Test->TestEqual(TEXT("Owner receives one H grant"), CountInputs(LocalASC, TEXT("InputTag.OpenLoadoutMenu")), 1);
					Test->TestFalse(TEXT("Fixed slots do not grant the legacy quick bar on spawn"),
						RemoteASC->GetActivatableAbilities().ContainsByPredicate([](const FGameplayAbilitySpec& Spec)
						{
							return Spec.Ability && Spec.Ability->GetClass()->GetFName() == TEXT("GA_QuickSlots_C");
						}));
					// The rest of this life exercises both real throw graphs with the cosmetics removed.
					Gear->UnequipAll();
					SetMenuKey(Local, IE_Pressed);
					RequestBounce(ClientShop);
					Next(100);
					return false;
				}
			case 100:
				{
					if (!bReady || !BounceResult.IsSet() || Wait < 0.8 || !Pawn->GetCharacterMovement()->IsMovingOnGround())
					{
						return false;
					}
					Test->TestTrue(TEXT("First spawn reaches the price check"), BounceResult.GetValue() == EArenaPurchaseResult::Insufficient);
					Test->TestTrue(TEXT("Actual H opens the tree at zero balance"), IsTalentTreeActive(LocalASC) && Active<UArenaTalentScreen>(Client));
					Test->TestTrue(TEXT("Opening purchase leaves both snapshots unchanged"), Authority.Owned.IsEmpty() && Owner.Owned.IsEmpty() &&
						Authority.Balance == 0 && Owner.Balance == 0);
					Test->TestEqual(TEXT("Opening purchase cannot grant movement"), CountInputs(RemoteASC, TEXT("InputTag.Mobility")), 0);
					Test->TestEqual(TEXT("Only the two starting items remain"), RemoteInventory->GetAllItems().Num(), 2);
					Press(Local, TEXT("InputTag.OpenLoadoutMenu"));
					Next(106);
					return false;
				}
			case 106:
				{
					if (!bReady || Wait < 0.4)
					{
						return false;
					}
					const auto* Gear = Owner.Avatar->FindComponentByClass<UArenaEquipmentManagerComponent>();
					if (!IsValid(Gear) || !Gear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass()).IsEmpty())
					{
						Status += TEXT(" waiting for the owner to receive cosmetic removal");
						return false;
					}
					Test->TestTrue(TEXT("Second H restores combat and leaves the chamber effect intact"),
						!Active<UArenaTalentScreen>(Client) && !IsTalentTreeActive(LocalASC) && ClientShop->CanShop());
					Test->TestTrue(TEXT("Closing the tree shows the opening balance and shortcut"),
						ShowsCharge(Local, 0) && ShowsTalentShortcut(Local, EKeys::H));
					CheckCards(Local, LocalInventory, false, false);
					Capture(Client, TEXT("Opening"));
					// Capture each launch in the thrower's frame before the pawn can turn or the projectile can hit scenery.
					WatchProjectiles(Server, Pawn);
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next(101);
					return false;
				}
			case 101:
				{
					if (!bReady || Wait < 0.65 || Shots->IsEmpty() || !RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1))
					{
						return false;
					}
					Test->TestEqual(TEXT("One primary press spawns a single projectile"), Shots->Num(), 1);
					Test->TestTrue(TEXT("The disc launches on the left even without cosmetics"),
						Origins->IsValidIndex(0) && (*Origins)[0].Y < 0.0);
					const auto* Primary = UArenaShurikenItemInstance::Find(Pawn);
					Test->TestTrue(TEXT("Opening projectile has no recall"), Primary && !IsValid(Primary->GetActiveShuriken()));
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Local->Input_AbilityInputTagPressed(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special")));
					Next();
					return false;
				}
			case 102:
				{
					if (!RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2))
					{
						return false;
					}
					FuseStart = Server->GetTimeSeconds();
					Test->TestTrue(TEXT("Secondary starts its cooldown while the primary is cooling"), RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1));
					Test->TestEqual(TEXT("No projectile from the repeated press or the held secondary"), Shots->Num(), 1);
					Next();
					return false;
				}
			case 103:
				{
					if (Server->GetTimeSeconds() - FuseStart < 0.85)
					{
						return false;
					}
					Capture(Client, TEXT("Cooking"));
					Local->Input_AbilityInputTagReleased(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special")));
					Next();
					return false;
				}
			case 104:
				{
					if (Shots->Num() < 2)
					{
						return false;
					}
					Test->TestTrue(TEXT("The cooked grenade launches on the right even without cosmetics"),
						Origins->IsValidIndex(1) && (*Origins)[1].Y > 0.0);
					if (Origins->Num() == 2)
					{
						Test->AddInfo(FString::Printf(TEXT("Launch offsets relative to the thrower: disc %s, grenade %s"),
							*(*Origins)[0].ToString(), *(*Origins)[1].ToString()));
					}
					AArenaGrenadeBase* Shot = (*Shots)[1].Get();
					if (!Test->TestTrue(TEXT("Montage spawns the real tactical grenade"), IsValid(Shot) && Shot->IsA<AArenaTacticalGrenade>() &&
						Shot->GetGrenadeDefinitionData() == ServerShop->Resolve(EArenaTalentSlot::Secondary, {}).Grenade))
					{
						return true;
					}
					Next();
					return false;
				}
			case 105:
				{
					if ((*Shots)[1].IsValid())
					{
						return false;
					}
					const double Elapsed = Server->GetTimeSeconds() - FuseStart;
					Test->AddInfo(FString::Printf(TEXT("Cooked secondary detonated %.3f seconds after server press"), Elapsed));
					Test->TestTrue(TEXT("Cooking and montage time count toward 3.5 second fuse"), Elapsed > 3.1 && Elapsed < 3.95);
					Test->TestEqual(TEXT("No duplicate in-hand timeout after release"), Shots->Num(), 2);
					Test->TestTrue(TEXT("Secondary cooldown outlasts the fuse"), RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));
					Server->RemoveOnActorSpawnedHandler(SpawnHandle);
					OldPawn = Pawn;
					OldHost = Other;
					Evacuate(Pawn);
					Evacuate(Other);
					Next(1);
					return false;
				}
			case 1:
				{
					if (!bReady || RemoteASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity) || HostASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity) ||
						LocalASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity))
					{
						return false;
					}
					Test->TestFalse(TEXT("Leaving the initial chamber removes the shop tag from both peers"),
						RemoteASC->HasMatchingGameplayTag(ShopTag) || LocalASC->HasMatchingGameplayTag(ShopTag));
					Test->TestFalse(TEXT("Leaving the chamber removes the talent cue from both peers"),
						RemoteASC->IsGameplayCueActive(HintCue) || LocalASC->IsGameplayCueActive(HintCue));
					Test->TestTrue(TEXT("Leaving the chamber removes the talent widget"), FindHintWidgets(Local).IsEmpty());
					// Trade kills. Both real lethal effects use the PlayerState ASC, even after the first death.
					Eliminate(RemoteASC, HostASC);
					Test->TestEqual(TEXT("Killer gets two"), Authority.Balance, 2);
					Test->TestEqual(TEXT("Victim gets one"), HostShop->GetSnapshot().Balance, 1);
					Eliminate(HostASC, RemoteASC);
					Eliminate(HostASC, RemoteASC);
					Test->TestEqual(TEXT("One settlement per life"), Authority.Balance, 3);
					Test->TestEqual(TEXT("Only one enemy kill"), HostShop->GetSnapshot().Balance, 3);
					Test->TestFalse(TEXT("No shopping during death"), ServerShop->CanShop());
					ServerShop->RequestPurchase(TEXT("Roll"));
					Test->TestTrue(TEXT("No transaction while dead"), Authority.Owned.IsEmpty() && Authority.Balance == 3);
					Next();
					return false;
				}
			case 2:
				{
					if (!bReady || !bChamberTags || OldPawn.Get() == Pawn || OldHost.Get() == Other || !ClientShop->CanShop() || !ServerShop->CanShop() || Owner.Balance != 3)
					{
						return false;
					}
					Test->TestTrue(TEXT("Respawn restores actual client room and wallet"), Owner.Balance == Authority.Balance && Owner.Owned.IsEmpty());
					Test->TestTrue(TEXT("The chamber permits shopping again after a death"), bChamberTags && ClientShop->CanOpenTalentTree());
					Test->TestTrue(TEXT("Respawning in the chamber shows the earned charge"), ShowsCharge(Local, Owner.Balance));
					CheckChamberEffect(RemoteASC);
					RoomPoint = Pawn->GetActorLocation();
					// Exercise the project's real IMC_Default -> IA_OpenLoadoutMenu -> Enhanced Input binding.
					SetMenuKey(Local, IE_Pressed);
					Next();
					return false;
				}
			case 3:
				{
					UArenaTalentScreen* Screen = Active<UArenaTalentScreen>(Client);
					if (Wait < 0.6 || !Screen)
					{
						return false;
					}
					if (bCapture && !CheckTreeViewports(Screen, ClientShop->GetDefinition()))
					{
						return false;
					}
					Test->TestTrue(TEXT("Real H input activates the owner ability until the menu closes"), IsTalentTreeActive(LocalASC));
					Test->TestFalse(TEXT("The server does not run a remote player's local menu"), IsTalentTreeActive(RemoteASC));
					Test->TestTrue(TEXT("The active menu blocks combat but allows purchases"),
						LocalASC->HasMatchingGameplayTag(MenuOpen) && !UArenaAbilitySystemComponent::CanUseCombatInput(Owner.Avatar) && ClientShop->CanShop());
					if (!Click(Screen->GetWidgetFromName(TEXT("Node_Roll"))))
					{
						return true;
					}
					Next();
					return false;
				}
			case 4:
				{
					UArenaConfirmationScreen* Dialog = Active<UArenaConfirmationScreen>(Client);
					if (!Dialog || Wait < 0.5)
					{
						return false;
					}
					Capture(Client, TEXT("Confirm"));
					UDynamicEntryBox* Buttons = Cast<UDynamicEntryBox>(Dialog->GetWidgetFromName(TEXT("EntryBox_Buttons")));
					if (!Test->TestTrue(TEXT("Confirmation actions loaded"), Buttons && Buttons->GetAllEntries().Num() == 2) ||
						!Click(Buttons->GetAllEntries()[bCancelledOnce ? 0 : 1]))
					{
						return true;
					}
					Next(bCancelledOnce ? 5 : 120);
					return false;
				}
			case 120:
				{
					UArenaTalentScreen* Screen = Active<UArenaTalentScreen>(Client);
					if (Wait < 0.5 || !Screen || Active<UArenaConfirmationScreen>(Client))
					{
						return false;
					}
					Test->TestTrue(TEXT("Cancelling restores the tree without a transaction"),
						Authority.Balance == 3 && Owner.Balance == 3 && Owner.Owned.IsEmpty() && Authority.Owned.IsEmpty());
					bCancelledOnce = true;
					if (bCapture)
					{
						UWidget* Roll = Screen->GetWidgetFromName(TEXT("Node_Roll"));
						Test->TestTrue(TEXT("Cancellation restores keyboard focus to the inspected node"),
							Roll && (Roll->HasAnyUserFocus() || Roll->HasFocusedDescendants()));
						if (!NavigateTo(Screen, ClientShop->GetDefinition(), TEXT("Dash")) || !NavigateTo(Screen, ClientShop->GetDefinition(), TEXT("Roll")))
						{
							return true;
						}
						PressKey(EKeys::Enter);
					}
					else if (!Click(Screen->GetWidgetFromName(TEXT("Node_Roll"))))
					{
						return true;
					}
					Next(4);
					return false;
				}
			case 5:
				{
					if (!Authority.Owned.Contains(TEXT("Roll")) || !Owner.Owned.Contains(TEXT("Roll")) || Wait < 0.6)
					{
						return false;
					}
					Capture(Client, TEXT("Purchased"));
					Test->TestFalse(TEXT("Team deathmatch cannot refund an owned node"), ServerShop->RefundTrainingBuild());
					Test->TestFalse(TEXT("Training charge stays disabled even while shopping"), ServerShop->AddTrainingCharge(35));
					Test->TestEqual(TEXT("Server debits once"), Authority.Balance, 0);
					Test->TestEqual(TEXT("Owning client receives debit"), Owner.Balance, 0);
					Test->TestEqual(TEXT("One roll skill"), CountInputs(RemoteASC, TEXT("InputTag.Mobility")), 1);
					Test->TestTrue(TEXT("A purchase keeps the local menu ability active"), IsTalentTreeActive(LocalASC));
					UArenaTalentScreen* Screen = Active<UArenaTalentScreen>(Client);
					if (!Test->TestNotNull(TEXT("Shop remains open"), Screen) || !Click(Screen->GetWidgetFromName(TEXT("Node_Dash"))))
					{
						return true;
					}
					const UTextBlock* Detail = Cast<UTextBlock>(Screen->GetWidgetFromName(TEXT("DetailTitle")));
					Test->TestTrue(TEXT("The excluded dash names the purchased roll"),
						Detail && Detail->GetText().ToString().Contains(ClientShop->GetDefinition()->FindNode(TEXT("Roll"))->Title.ToString()) &&
						!Active<UArenaConfirmationScreen>(Client));
					ClientShop->RequestPurchase(TEXT("Roll"));
					ClientShop->RequestPurchase(TEXT("Dash"));
					ClientShop->RequestPurchase(TEXT("Bounce3"));
					const auto* Inventory = Local->FindComponentByClass<UArenaInventoryManagerComponent>();
					Test->TestTrue(TEXT("An unconfirmed purchase leaves the replicated combat loadout intact"),
						Inventory->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot::Primary)) &&
						Inventory->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot::Secondary)) &&
						Inventory->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot::Mobility)));
					Next();
					return false;
				}
			case 6:
				{
					if (!bReady || Wait < 0.3)
					{
						return false;
					}
					Capture(Client, TEXT("Conflict"));
					Test->TestNotNull(TEXT("A rejected request preserves the primary grant"), LocalInventory->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot::Primary)));
					Test->TestTrue(TEXT("Duplicate, excluded and out-of-order purchases have no effect"), Authority.Balance == 0 && Authority.Owned.Num() == 1);
					Evacuate(Pawn);
					Test->TestFalse(TEXT("Leaving blocks purchases immediately"), ServerShop->CanShop());
					Test->TestFalse(TEXT("Both GE tags are removed on exit"),
						RemoteASC->HasMatchingGameplayTag(ShopTag) || RemoteASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
					RequestBounce(ClientShop);
					Next();
					return false;
				}
			case 7:
				{
					if (!bReady || !BounceResult.IsSet() || LocalASC->HasMatchingGameplayTag(ShopTag) || Active<UArenaTalentScreen>(Client) || Wait < 0.4)
					{
						return false;
					}
					Test->TestFalse(TEXT("Leaving the chamber ends the menu ability"), IsTalentTreeActive(LocalASC));
					Test->TestFalse(TEXT("Closing the menu removes its active tag"), LocalASC->HasMatchingGameplayTag(MenuOpen));
					Test->TestNull(TEXT("No modal remains after leaving"), Active<UArenaConfirmationScreen>(Client));
					Test->TestTrue(TEXT("Exiting with the tree open removes its hint widget"), FindHintWidgets(Local).IsEmpty());
					Capture(Client, TEXT("OutsideChamber"));
					Test->TestTrue(TEXT("The server rejects the same RPC outside the chamber before checking balance"),
						BounceResult.GetValue() == EArenaPurchaseResult::Locked && !ClientShop->CanShop() && Authority.Owned.Num() == 1);
					Pawn->SetActorLocation(RoomPoint, false, nullptr, ETeleportType::TeleportPhysics);
					Pawn->GetCharacterMovement()->StopMovementImmediately();
					Next(115);
					return false;
				}
			case 115:
				{
					if (!bReady || !bChamberTags || Wait < 0.4)
					{
						return false;
					}
					CheckChamberEffect(RemoteASC);
					Test->TestTrue(TEXT("Returning alive restores shopping on both peers"), ServerShop->CanShop() && ClientShop->CanShop());
					Test->TestTrue(TEXT("Returning alive restores the owner's talent cue"), LocalASC->IsGameplayCueActive(HintCue));
					Test->TestTrue(TEXT("Returning alive restores the shortcut with the post-purchase balance"),
						ShowsTalentShortcut(Local, EKeys::H) && ShowsCharge(Local, Owner.Balance));
					Capture(Client, TEXT("BackInChamber"));
					SetMenuKey(Local, IE_Pressed);
					RequestBounce(ClientShop);
					Next();
					return false;
				}
			case 116:
				{
					if (!BounceResult.IsSet() || Wait < 0.5)
					{
						return false;
					}
					Test->TestTrue(TEXT("Real H reopens the tree without respawning"), bChamberTags &&
						IsTalentTreeActive(LocalASC) && Active<UArenaTalentScreen>(Client));
					Test->TestTrue(TEXT("Re-entry restores the price check without changing the build"),
						BounceResult.GetValue() == EArenaPurchaseResult::Insufficient && Authority.Owned.Num() == 1 && Authority.Balance == 0);
					OldPawn = Pawn;
					Evacuate(Pawn);
					Next(8);
					return false;
				}
			case 8:
				{
					if (!bReady || RemoteASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity) || LocalASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity))
					{
						return false;
					}
					Test->TestFalse(TEXT("No shopping tag survives the second exit"),
						RemoteASC->HasMatchingGameplayTag(ShopTag) || LocalASC->HasMatchingGameplayTag(ShopTag));
					Eliminate(HostASC, RemoteASC);
					Next();
					return false;
				}
			case 9:
				{
					if (!bReady || Pawn == OldPawn.Get() || !ClientShop->CanShop() || Owner.Balance != 1)
					{
						return false;
					}
					// The ASC shop tag and PlayerState can arrive before the new controller inventory and item subobjects.
					// While waiting for each slot, require any already replicated spec to reject stale input.
					bool bWaitingForGrant = false;
					for (EArenaTalentSlot Slot : {EArenaTalentSlot::Primary, EArenaTalentSlot::Secondary})
					{
						if (LocalInventory->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(Slot)))
						{
							continue;
						}
						bWaitingForGrant = true;
						const FGameplayTag Input = FGameplayTag::RequestGameplayTag(Slot == EArenaTalentSlot::Primary ?
							TEXT("InputTag.Grenade.Primary") : TEXT("InputTag.Grenade.Special"));
						for (const auto& Spec : LocalASC->GetActivatableAbilities())
						{
							const UGameplayAbility* Ability = Spec.GetPrimaryInstance();
							if (Ability && Spec.GetDynamicSpecSourceTags().HasTagExact(Input) &&
								Ability->CanActivateAbility(Spec.Handle, LocalASC->AbilityActorInfo.Get(), nullptr, nullptr, nullptr))
							{
								Test->AddError(TEXT("A partially replicated grenade slot could activate after respawn"));
								return true;
							}
						}
					}
					if (bWaitingForGrant)
					{
						Status += TEXT(" Waiting for the new avatar's grenade grants");
						return false;
					}
					Test->TestTrue(TEXT("Next life retains purchased roll and balance"), Authority.Owned.Contains(TEXT("Roll")) && Authority.Balance == 1);
					Test->TestEqual(TEXT("Restored movement is not stacked"), CountInputs(RemoteASC, TEXT("InputTag.Mobility")), 1);
					Test->TestTrue(TEXT("Respawn restores both item definitions on the server and owner"),
						HasCurrentGrenades(Remote, ServerShop) && HasCurrentGrenades(Local, ClientShop));
					Test->TestEqual(TEXT("Restored primary not duplicated"), CountInputs(RemoteASC, TEXT("InputTag.Grenade.Primary")), 1);
					Test->TestEqual(TEXT("Restored secondary not duplicated"), CountInputs(RemoteASC, TEXT("InputTag.Grenade.Special")), 1);
					Next();
					return false;
				}
			case 10:
				{
					if (!bReady || Wait < 0.95 || !Pawn->GetCharacterMovement()->IsMovingOnGround())
					{
						return false;
					}
					Capture(Client, TEXT("Respawn"));
					RollStart = Pawn->GetActorLocation();
					Press(Local, TEXT("InputTag.Mobility"));
					Next();
					return false;
				}
			case 11:
				{
					if (!bReady || Wait < 0.8 || !RemoteASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.DodgeRoll"))))
					{
						return false;
					}
					Test->TestTrue(TEXT("Client shift moved the authoritative avatar"), FVector::Dist2D(RollStart, Pawn->GetActorLocation()) > 80);
					CheckCooldown(Client, TAG_LoadoutType_Ability_MovementAbility);
					Capture(Client, TEXT("AfterRoll"));
					Shots->Reset();
					WatchProjectiles(Server);
					Local->Input_AbilityInputTagPressed(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special")));
					Next(110);
					return false;
				}
			case 110:
				{
					if (!RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2) || Wait < 0.5)
					{
						return false;
					}
					Test->TestTrue(TEXT("Still eligible in the chamber"), ClientShop->CanShop());
					Press(Local, TEXT("InputTag.OpenLoadoutMenu"));
					Next();
					return false;
				}
			case 111:
				{
					if (Wait < 3.4 || Shots->IsEmpty())
					{
						return false;
					}
					Test->TestNull(TEXT("The shop cannot steal a held grenade release"), Active<UArenaTalentScreen>(Client));
					Test->TestFalse(TEXT("Cooking the grenade blocks menu activation"), IsTalentTreeActive(LocalASC));
					Local->Input_AbilityInputTagReleased(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special")));
					Next();
					return false;
				}
			case 112:
				{
					if (Wait < 0.6)
					{
						return false;
					}
					Test->TestTrue(TEXT("Held beyond the fuse detonates once with no extra throw"), Shots->Num() == 1 && !(*Shots)[0].IsValid());
					Server->RemoveOnActorSpawnedHandler(SpawnHandle);
					OldPawn = Pawn;
					UArenaHealthComponent::FindHealthComponent(Pawn)->DamageSelfDestruct(true);
					Test->TestEqual(TEXT("Fall earns no points"), Authority.Balance, 1);
					Test->TestEqual(TEXT("No kill credit for fall"), HostShop->GetSnapshot().Balance, 5);
					Test->TestFalse(TEXT("Death closes shopping immediately"), ServerShop->CanShop());
					Next(12);
					return false;
				}
			case 12:
				{
					if (!bReady || Pawn == OldPawn.Get() || !ClientShop->CanShop())
					{
						return false;
					}
					Press(Local, TEXT("InputTag.OpenLoadoutMenu"));
					Next(bCapture ? 113 : 13);
					return false;
				}
			case 113:
				{
					UArenaTalentScreen* Screen = Active<UArenaTalentScreen>(Client);
					if (!Screen || Wait < 0.5)
					{
						return false;
					}
					if (!NavigateTo(Screen, ClientShop->GetDefinition(), TEXT("Bounce1")))
					{
						return true;
					}
					PressKey(EKeys::H);
					Next();
					return false;
				}
			case 114:
				{
					if (Wait < 0.5)
					{
						return false;
					}
					if (!Test->TestTrue(TEXT("Keyboard H closes a focused tree without losing eligibility"),
						!Active<UArenaTalentScreen>(Client) && !IsTalentTreeActive(LocalASC) && ClientShop->CanShop() && ServerShop->CanShop()))
					{
						return true;
					}
					Press(Local, TEXT("InputTag.OpenLoadoutMenu"));
					Next(13);
					return false;
				}
			case 13:
				{
					if (!Active<UArenaTalentScreen>(Client) || Wait < 0.3)
					{
						return false;
					}
					OldPawn = Pawn;
					UArenaHealthComponent::FindHealthComponent(Pawn)->DamageSelfDestruct(false);
					Test->TestTrue(TEXT("Suicide awards neither side"), Authority.Balance == 1 && HostShop->GetSnapshot().Balance == 5);
					Next();
					return false;
				}
			case 14:
				{
					if (Active<UArenaTalentScreen>(Client) || ClientShop->CanShop())
					{
						return false;
					}
					Test->TestFalse(TEXT("Death ends the menu ability"), IsTalentTreeActive(LocalASC));
					Test->TestFalse(TEXT("Death blocks shopping in the chamber"), ServerShop->CanShop() || ClientShop->CanShop());
					Next();
					return false;
				}
			case 15:
				{
					if (!bReady || Pawn == OldPawn.Get() || !ClientShop->CanShop() || Wait < 0.5)
					{
						return false;
					}
					Test->TestTrue(TEXT("Nothing lost on self-destruction"), Owner.Balance == 1 && Owner.Owned.Contains(TEXT("Roll")));
					SetMenuKey(Local, IE_Pressed);
					Next(121);
					return false;
				}
			case 121:
				{
					if (!Active<UArenaTalentScreen>(Client) || Wait < 0.3)
					{
						return false;
					}
					// Drop only the effect. No exit, death or new snapshot can close the owner's screen here.
					Test->TestEqual(TEXT("The chamber effect is the only shop tag source"),
						RemoteASC->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(ShopTag)), 1);
					Next();
					return false;
				}
			case 122:
				{
					if (LocalASC->HasMatchingGameplayTag(ShopTag) || Wait < 0.5)
					{
						return false;
					}
					Test->TestTrue(TEXT("Effect removal alone ends H and prevents shopping on both peers"),
						!RemoteASC->HasMatchingGameplayTag(ShopTag) && !ServerShop->CanShop() && !ClientShop->CanShop() &&
						!Active<UArenaTalentScreen>(Client) && !IsTalentTreeActive(LocalASC));
					Test->TestTrue(TEXT("Removing the GE while still inside removes the talent widget"), FindHintWidgets(Local).IsEmpty());
					Capture(Client, TEXT("ChamberWithoutEffect"));
					// Separate presentation from permission without changing the pawn, inventory or balance.
					RemoteASC->AddGameplayCue(HintCue);
					Next();
					return false;
				}
			case 123:
				{
					if (!LocalASC->IsGameplayCueActive(HintCue) || Wait < 0.3)
					{
						return false;
					}
					CueLabel = FindChargeText(Local);
					const auto* Panel = FindVisibleTalentPanel(Local);
					const auto* Shortcut = Panel ? Panel->GetWidgetFromName(TEXT("Shortcut")) : nullptr;
					Test->TestTrue(TEXT("The cue alone presents the balance without granting shop access"),
						ShowsCharge(Local, Owner.Balance) && Shortcut && !Shortcut->IsVisible() && !ClientShop->CanShop() && !ServerShop->CanShop());
					Capture(Client, TEXT("TalentCueOnly"));
					// The owning client can receive the cue before the shop tag.
					RemoteASC->AddLooseGameplayTag(ShopTag, 1, EGameplayTagReplicationState::TagOnly);
					Next();
					return false;
				}
			case 124:
				{
					if (!LocalASC->HasMatchingGameplayTag(ShopTag) || Wait < 0.3)
					{
						return false;
					}
					Test->TestTrue(TEXT("Late shop permission adds the shortcut without replaying the cue"),
						LocalASC->IsGameplayCueActive(HintCue) && ClientShop->CanOpenTalentTree() &&
						CueLabel.Get() == FindChargeText(Local) && ShowsTalentShortcut(Local, EKeys::H));
					Capture(Client, TEXT("TalentPermissionArrived"));
					if (!Test->TestNotNull(TEXT("The owner has a HUD"), Local->GetHUD()))
					{
						return true;
					}
					Local->GetHUD()->bShowHUD = false;
					Next(126);
					return false;
				}
			case 126:
				{
					if (Wait < 0.2)
					{
						return false;
					}
					Test->TestTrue(TEXT("Hiding the HUD suppresses the hint without removing the cue widget"),
						FindHintWidgets(Local).Num() == 1 && !FindChargeText(Local));
					Local->GetHUD()->bShowHUD = true;
					Next();
					return false;
				}
			case 127:
				{
					if (Wait < 0.2)
					{
						return false;
					}
					Test->TestTrue(TEXT("Showing the HUD restores the same cue widget"),
						CueLabel.IsValid() && CueLabel.Get() == FindChargeText(Local));
					RemoteASC->RemoveGameplayCue(HintCue);
					Next(125);
					return false;
				}
			case 125:
				{
					if (LocalASC->IsGameplayCueActive(HintCue) || !LocalASC->HasMatchingGameplayTag(ShopTag) || Wait < 0.3)
					{
						return false;
					}
					Test->TestTrue(TEXT("The shop permission alone still allows purchases"), ServerShop->CanShop() && ClientShop->CanShop());
					Test->TestTrue(TEXT("Shop permission without the cue leaves no talent widget"), FindHintWidgets(Local).IsEmpty());
					RemoteASC->RemoveLooseGameplayTag(ShopTag, 1, EGameplayTagReplicationState::TagOnly);
					PreviousServer = Server;
					UArenaSystemStatics::PlayNextGame(Server);
					Test->TestTrue(TEXT("Production restart begins seamless travel"), Server->IsInSeamlessTravel());
					Next(16);
					return false;
				}
			case 16:
				{
					if (!bReady || !bChamberTags || Server == PreviousServer.Get() || Server->IsInSeamlessTravel() || Client->IsInSeamlessTravel() ||
						!ServerShop->CanShop() || !ClientShop->CanShop() || !HostShop->CanShop() || CountInputs(LocalASC, TEXT("InputTag.Grenade.Primary")) != 1)
					{
						return false;
					}
					if (!HasStartingGrants(Local))
					{
						Status += TEXT(" waiting for the new owner inventory and both item specs");
						return false;
					}
					Test->TestTrue(TEXT("Seamless restart resets wallets and purchases"),
						Authority.Balance == 0 && Authority.Owned.IsEmpty() && Owner.Balance == 0 && Owner.Owned.IsEmpty() &&
						HostShop->GetSnapshot().Balance == 0 && HostShop->GetSnapshot().Owned.IsEmpty());
					CheckChamberEffect(RemoteASC);
					Test->TestTrue(TEXT("The new opening chamber allows H without carrying over the old menu"),
						ServerShop->CanOpenTalentTree() && ClientShop->CanOpenTalentTree() && !IsTalentTreeActive(LocalASC));
					Test->TestTrue(TEXT("The next round shows the reset balance with the chamber cue"), ShowsCharge(Local, 0));
					Test->TestEqual(TEXT("Old roll grant gone after restart"), CountInputs(RemoteASC, TEXT("InputTag.Mobility")), 0);
					Test->TestEqual(TEXT("Two items after restart"), RemoteInventory->GetAllItems().Num(), 2);
					Test->TestTrue(TEXT("The restarted avatars have exactly one new grant for each starting grenade"),
						HasStartingGrants(Host) && HasStartingGrants(Remote) && HasCurrentGrenades(Remote, ServerShop) &&
						HasCurrentGrenades(Local, ClientShop));
					Shots->Reset();
					WatchProjectiles(Server);
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
			case 17:
				{
					// The primary montage blocks the secondary input until it finishes on both peers.
					if (Shots->IsEmpty() || RemoteASC->IsUsingItemAbility() || LocalASC->IsUsingItemAbility() ||
						!RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1) || !LocalASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1))
					{
						return false;
					}
					Local->Input_AbilityInputTagPressed(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special")));
					Next();
					return false;
				}
			case 18:
				{
					if (Wait < 0.25 || !RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2))
					{
						return false;
					}
					Local->Input_AbilityInputTagReleased(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special")));
					Next();
					return false;
				}
			case 19:
				{
					if (Shots->Num() < 2 || !LocalASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2))
					{
						return false;
					}
					Server->RemoveOnActorSpawnedHandler(SpawnHandle);
					Test->TestEqual(TEXT("Exactly two remote throws after the restart"), Shots->Num(), 2);
					Test->TestTrue(TEXT("Both post-travel casts keep their new grants"), HasStartingGrants(Remote) && HasStartingGrants(Local));
					return true;
				}
			default:
				return true;
			}
		}

	private:
		bool CheckGrenadePortal(AArenaPlayerController* Host, AArenaPlayerController* Local, double Wait)
		{
			// Fire through both ends of each pair. The primary sweeps manually and the secondary uses projectile movement.
			const bool bPrimary = Stage % 4 < 2;
			if (Stage % 2 == 0)
			{
				UClass* GateClass = LoadClass<AActor>(nullptr, Stage < 4
					? TEXT("/Game/Blueprints/Actor/B_Teleport_Red.B_Teleport_Red_C")
					: TEXT("/Game/Blueprints/Actor/B_Teleport_Blue.B_Teleport_Blue_C"));
				if (!Test->TestNotNull(TEXT("The portal class loads"), GateClass))
				{
					return true;
				}
				TArray<AActor*> Gates;
				for (TActorIterator<AActor> It(Host->GetWorld(), GateClass); It; ++It)
				{
					Gates.Add(*It);
				}
				if (!Test->TestEqual(TEXT("TDM has two linked gates of this color"), Gates.Num(), 2))
				{
					return true;
				}

				AActor* Entry = Gates[bPrimary ? 0 : 1];
				PortalExit = Gates[bPrimary ? 1 : 0];
				const UBoxComponent* Trigger = Entry->FindComponentByClass<UBoxComponent>();
				const FGameplayTag Slot = bPrimary ? TAG_LoadoutType_Grenade_PrimaryGrenade : TAG_LoadoutType_Grenade_SecondaryGrenade;
				const UArenaInventoryManagerComponent* Inventory = Host->FindComponentByClass<UArenaInventoryManagerComponent>();
				const UArenaInventoryItemInstance* Item = Inventory ? Inventory->FindGrantedItem(Slot) : nullptr;
				const UArenaGrenadeDefinitionData* Definition = Item ? Item->GetCurrentGrenadeDef() : nullptr;
				if (!Test->TestNotNull(TEXT("The gate has an entrance"), Trigger) || !Test->TestNotNull(TEXT("The slot grants a grenade"), Definition))
				{
					return true;
				}
				const FVector Facing = Entry->GetActorForwardVector();
				const FTransform Launch((-Facing).Rotation(), Trigger->GetComponentLocation() + Facing * 300.0);
				PortalShot = UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(Host, Launch, Definition, Host->GetArenaPlayerState(), Host->GetPawn());
				Status = FString::Printf(TEXT("Launched %s at %s"), *GetNameSafe(Definition), *GetNameSafe(Entry));
				Next();
				return false;
			}

			if (!PortalShot.IsValid() || !PortalExit.IsValid() || Wait > 3.0)
			{
				Test->AddError(FString::Printf(TEXT("Stage %d failed to deliver the grenade to %s on both peers"), Stage, *GetNameSafe(PortalExit.Get())));
				return true;
			}
			const FVector Location = PortalShot->GetActorLocation();
			if (FVector::DistSquared(Location, PortalExit->GetActorLocation()) > FMath::Square(900.0))
			{
				return false;
			}

			const UArenaGrenadeDefinitionData* Definition = PortalShot->GetGrenadeDefinitionData();
			for (AArenaGrenadeBase* Proxy : TActorRange<AArenaGrenadeBase>(Local->GetWorld()))
			{
				if (Proxy->GetGrenadeDefinitionData() == Definition && FVector::DistSquared(Proxy->GetActorLocation(), Location) < FMath::Square(400.0))
				{
					const FVector Direction = PortalExit->GetActorForwardVector();
					const double Speed = FVector::DotProduct(PortalShot->GetVelocity(), Direction);
					const double ClientSpeed = FVector::DotProduct(Proxy->GetReplicatedMovement().LinearVelocity, Direction);
					Test->TestTrue(TEXT("The grenade leaves along the exit arrow at half speed"), FMath::IsNearlyEqual(Speed, Definition->ProjectileSpeed * 0.5, 5.0));
					Test->TestTrue(TEXT("The client receives the redirected velocity"), FMath::IsNearlyEqual(ClientSpeed, Speed, 5.0));
					Test->TestTrue(TEXT("The grenade retains its original instigator"), PortalShot->GetInstigator() == Host->GetPawn());
					Status = FString::Printf(TEXT("Replicated %s at %s, speed %.1f"), *GetNameSafe(Definition), *GetNameSafe(PortalExit.Get()), Speed);
					PortalShot->Destroy();
					Next();
					return Stage == 8;
				}
			}
			return false;
		}

		bool CheckLateGrenade(AArenaPlayerController* Host, AArenaPlayerController* Remote, AArenaPlayerController* Local, double Wait)
		{
			const auto* Shop = Host->GetArenaPlayerState()->GetProgression();
			const auto* Definition = Shop->Resolve(EArenaTalentSlot::Secondary).Grenade;
			const FVector View = Remote->GetPawn()->GetActorLocation();
			if (Stage == 0)
			{
				// No channel exists when the host launches outside this connection's relevancy range.
				const FTransform Launch(FRotator::ZeroRotator, View + FVector(0, 0, 100000));
				LateGrenade = Cast<AArenaTacticalGrenade>(UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(
					Host, Launch, Definition, Host->GetArenaPlayerState(), Host->GetPawn()));
				if (!Test->TestTrue(TEXT("The launch is outside the remote player's relevancy range"), LateGrenade.IsValid() &&
					!LateGrenade->IsNetRelevantFor(Remote, Remote->GetViewTarget(), View)))
				{
					return true;
				}
				Next();
				return false;
			}

			if (!LateGrenade.IsValid())
			{
				Test->AddError(TEXT("The authoritative grenade expired before the late proxy was checked"));
				return true;
			}
			if (Stage == 1)
			{
				if (Wait < 0.25)
				{
					return false;
				}
				Test->TestFalse(TEXT("The client missed the launch multicast"), bool(TActorIterator<AArenaTacticalGrenade>(Local->GetWorld())));
				LateGrenade->SetActorLocation(View + FVector(0, 0, 1800), false, nullptr, ETeleportType::TeleportPhysics);
				LateGrenade->ForceNetUpdate();
				Next();
				return false;
			}
			for (AArenaTacticalGrenade* Proxy : TActorRange<AArenaTacticalGrenade>(Local->GetWorld()))
			{
				if (Proxy->GetGrenadeDefinitionData() == Definition && Proxy->HasActorBegunPlay())
				{
					const auto* Movement = Proxy->FindComponentByClass<UProjectileMovementComponent>();
					const auto* Box = Proxy->FindComponentByClass<UBoxComponent>();
					const auto* ServerMovement = LateGrenade->FindComponentByClass<UProjectileMovementComponent>();
					const auto* ServerBox = LateGrenade->FindComponentByClass<UBoxComponent>();
					Test->TestTrue(TEXT("The server still simulates flight and collision"),
						ServerMovement && ServerMovement->IsActive() && ServerBox && ServerBox->IsCollisionEnabled());
					Test->TestTrue(TEXT("A late proxy never simulates flight locally"), Movement && !Movement->IsActive());
					Test->TestTrue(TEXT("A late proxy has no local collision"), Box && Box->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
					Test->TestEqual(TEXT("Initial replication carries the launch team"), Proxy->GetThrowerTeamId(), Host->GetArenaPlayerState()->GetTeamId());
					return true;
				}
			}
			return false;
		}

		void RestoreMenuBinding()
		{
			if (UEnhancedInputUserSettings* Settings = MenuSettings.Get())
			{
				FGameplayTagContainer Failures;
				for (const FMapPlayerKeyArgs& Binding : OriginalBindings)
				{
					Settings->MapPlayerKey(Binding, Failures);
					Test->TestTrue(TEXT("The original input binding was restored"), Failures.IsEmpty());
				}
				OriginalBindings.Reset();
				MenuSettings.Reset();
			}
		}

		bool CheckMenuBinding(AArenaPlayerController* Local, const UArenaProgressionDefinition* Definition, double Wait)
		{
			auto* Input = Local->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
			const auto* Config = Local->GetInputConfig();
			const auto* Action = Config ? Config->FindAbilityInputActionForTag(ArenaGameplayTags::InputTag_OpenLoadoutMenu) : nullptr;
			const auto* ASC = Local->GetArenaAbilitySystemComponent();
			auto* Screen = Active<UArenaTalentScreen>(Local->GetWorld());
			if (Stage == 0)
			{
				UEnhancedInputUserSettings* Settings = Input ? Input->GetUserSettings() : nullptr;
				const auto* Profile = Settings ? Settings->GetActiveKeyProfile() : nullptr;
				const auto* Mobility = Config ? Config->FindAbilityInputActionForTag(ArenaGameplayTags::InputTag_Mobility) : nullptr;
				if (!Test->TestTrue(TEXT("The owner has mappable menu and mobility actions"), Profile && Action && Mobility))
				{
					return true;
				}
				MenuSettings = Settings;
				const auto Remap = [this, Profile, Settings](const UInputAction* Target, FKey OldKey, FKey NewKey)
				{
					for (const auto& Pair : Profile->GetPlayerMappingRows())
					{
						for (const FPlayerKeyMapping& Mapping : Pair.Value.Mappings)
						{
							if (Mapping.GetAssociatedInputAction() == Target && Mapping.GetCurrentKey() == OldKey)
							{
								FMapPlayerKeyArgs Binding;
								Binding.MappingName = Pair.Key;
								Binding.HardwareDeviceId = Mapping.GetHardwareDeviceId().HardwareDeviceIdentifier;
								Binding.Slot = Mapping.GetSlot();
								Binding.NewKey = OldKey;
								OriginalBindings.Add(Binding);
								Binding.NewKey = NewKey;
								FGameplayTagContainer Failures;
								Settings->MapPlayerKey(Binding, Failures);
								return Failures.IsEmpty();
							}
						}
					}
					return false;
				};
				if (!Test->TestTrue(TEXT("Remap the two default slots"),
					Remap(Action, EKeys::H, EKeys::B) && Remap(Mobility, EKeys::LeftShift, EKeys::J)))
				{
					return true;
				}
				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Input->RequestRebuildControlMappings(Options);
				const TArray<FKey> Keys = Input->QueryKeysMappedToAction(Action);
				if (!Test->TestTrue(TEXT("The active profile replaces H with B"), Keys.Contains(EKeys::B) && !Keys.Contains(EKeys::H)))
				{
					return true;
				}
				Next();
				return false;
			}
			if (Wait < 0.35)
			{
				return false;
			}
			switch (Stage)
			{
			case 1:
				{
					Test->TestTrue(TEXT("The active HUD refreshes after remapping"), ShowsTalentShortcut(Local, EKeys::B));
					Capture(Local->GetWorld(), TEXT("RemappedHint"));
					SetMenuKey(Local, IE_Pressed, EKeys::B);
					Next();
					return false;
				}
			case 2:
				{
					SetMenuKey(Local, IE_Released, EKeys::B);
					if (!Test->TestTrue(TEXT("B opens the talent tree"), Screen && IsTalentTreeActive(ASC)))
					{
						return true;
					}
					const auto* Header = Cast<UTextBlock>(Screen->GetWidgetFromName(TEXT("MobilityKey")));
					const auto* Kit = Cast<UTextBlock>(Screen->GetWidgetFromName(TEXT("KitText")));
					const FText KeyName = EKeys::J.GetDisplayName(false);
					Test->TestTrue(TEXT("The mobility header and kit both show J"),
						Header && Kit && Header->GetText().EqualTo(KeyName) && Kit->GetText().ToString().Contains(KeyName.ToString(), ESearchCase::CaseSensitive));
					if (!Definition || !NavigateTo(Screen, Definition, TEXT("Roll"), EKeys::J))
					{
						return true;
					}
					PressKey(EKeys::H);
					Next();
					return false;
				}
			case 3:
				if (!Test->TestTrue(TEXT("Unbound H leaves the tree open"), Screen && IsTalentTreeActive(ASC)))
				{
					return true;
				}
				Capture(Local->GetWorld(), TEXT("RemappedTree"));
				PressKey(EKeys::B);
				Next();
				return false;
			default:
				Test->TestTrue(TEXT("The new key closes the tree and releases combat input"),
					!Screen && !IsTalentTreeActive(ASC) && !ASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_CombatInputBlocked));
				RestoreMenuBinding();
				return true;
			}
		}

		void CheckCards(AArenaPlayerController* Local, const UArenaInventoryManagerComponent* Inventory, bool bEmpty, bool bCooling,
			bool bHasSkills = false, bool bSkillsCooling = false)
		{
			TSet<FGameplayTag> Found;
			for (TObjectIterator<UUserWidget> It; It; ++It)
			{
				if (It->GetWorld() != Local->GetWorld() || It->GetOwningPlayer() != Local ||
					It->GetClass()->GetFName() != TEXT("W_GrenadeCooldownSlot_C") || !It->GetCachedWidget().IsValid())
				{
					continue;
				}
				const auto* Tag = FindFProperty<FStructProperty>(It->GetClass(), TEXT("SlotTag"));
				const auto* Binding = FindFProperty<FObjectPropertyBase>(It->GetClass(), TEXT("InventoryItemInstance"));
				const auto* Charging = FindFProperty<FBoolProperty>(It->GetClass(), TEXT("Charging"));
				const auto* Image = Cast<UImage>(It->GetWidgetFromName(TEXT("WeaponCard")));
				auto* Material = Image ? Cast<UMaterialInstanceDynamic>(Image->GetBrush().GetResourceObject()) : nullptr;
				if (!Tag || !Binding || !Charging || !Material)
				{
					continue;
				}

				const FGameplayTag Slot = *Tag->ContainerPtrToValuePtr<FGameplayTag>(*It);
				const auto* Source = Inventory->FindItemForCooldownSlot(Slot);
				const auto* Icon = Source ? Source->FindFragmentByClass<UInventoryFragment_QuickBarIcon>() : nullptr;
				const UTexture* Texture = Material->K2_GetTextureParameterValue(TEXT("IconTexture"));
				const UObject* Bound = Binding->GetObjectPropertyValue_InContainer(*It);
				const bool bGrenade = Slot == TAG_GrenadeSlot_1 || Slot == TAG_GrenadeSlot_2;
				const bool bShouldLock = bGrenade ? bEmpty : !bHasSkills;
				const bool bCharging = Charging->GetPropertyValue_InContainer(*It);
				const FString Label = FString::Printf(TEXT("Card stage %d %s source=%s bound=%s icon=%s charging=%d"), Stage,
					*Slot.ToString(), *GetNameSafe(Source), *GetNameSafe(Bound), *GetNameSafe(Texture), bCharging);
				Test->AddInfo(Label);
				Test->TestTrue(Label + TEXT(" binds the current item"), Bound == Source && (bShouldLock ? !Source : IsValid(Source)));
				if (!bShouldLock)
				{
					Test->TestTrue(Label + TEXT(" binds the current item icon"), Texture && Icon && Texture == Icon->Brush.GetResourceObject());
				}
				const float Glyph = Material->K2_GetScalarParameterValue(TEXT("Glyph"));
				Test->TestTrue(Label + TEXT(" shows the lock only on empty slots"), bShouldLock ? Glyph < -0.5f : Glyph >= 0.f);
				if (bShouldLock)
				{
					const auto* Timer = Cast<UTextBlock>(It->GetWidgetFromName(TEXT("CooldownTime")));
					Test->TestTrue(Label + TEXT(" hides the countdown on an empty slot"), Timer && !Timer->IsVisible());
				}
				Test->TestEqual(Label + TEXT(" preserves charging"), bCharging, bGrenade ? bCooling && Slot == TAG_GrenadeSlot_1 : bSkillsCooling);
				Found.Add(Slot);
			}
			Test->TestTrue(TEXT("The owner has both grenade cards and the Shift and Q cards"),
				Found.Contains(TAG_GrenadeSlot_1) && Found.Contains(TAG_GrenadeSlot_2) &&
				Found.Contains(TAG_LoadoutType_Ability_MovementAbility) && Found.Contains(TAG_LoadoutType_Ability_DeploymentAbility));
		}

		bool PrepareWindow(UWorld* Client)
		{
			if (bCapture && !bPreparedWindow && Client->GetGameViewport())
			{
				if (TSharedPtr<SWindow> Window = Client->GetGameViewport()->GetWindow())
				{
					// Earlier PIE tests can leave the editor's saved multiplayer window as small as 320 x 180.
					Window->Resize(RequestedWindow);
					bPreparedWindow = true;
					return true;
				}
			}
			return false;
		}

		AArenaCharacter* FindSimulatedPawn(const AArenaPlayerController* Local) const
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (Context.WorldType != EWorldType::PIE || !World || World == Local->GetWorld() ||
					!World->HasBegunPlay() || World->GetNetMode() != NM_Client)
				{
					continue;
				}
				for (TActorIterator<AArenaCharacter> It(World); It; ++It)
				{
					const auto* State = It->GetPlayerState<AArenaPlayerState>();
					if (State && State->GetPlayerId() == Local->GetArenaPlayerState()->GetPlayerId() &&
						It->GetLocalRole() == ROLE_SimulatedProxy && It->GetArenaAbilitySystemComponent() &&
						It->GetArenaAbilitySystemComponent()->GetAvatarActor() == *It)
					{
						return *It;
					}
				}
			}
			return nullptr;
		}

		bool CheckDelayedPassive(AArenaPlayerController* Remote, AArenaPlayerController* Local)
		{
			auto* Authority = Remote->GetArenaAbilitySystemComponent();
			auto* Owner = Local->GetArenaAbilitySystemComponent();
			const auto* Phases = Remote->GetWorld()->GetSubsystem<UArenaGamePhaseSubsystem>();
			if (!Phases || !Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))) ||
				!Authority || !Owner || !HasStartingGrants(Remote) || !HasStartingGrants(Local))
			{
				Status = TEXT("Waiting for the owner's starting items on both peers");
				return false;
			}

			switch (Stage)
			{
			case 0:
				{
					const auto Grant = [Authority](int32 Level)
					{
						return Authority->GiveAbility(FGameplayAbilitySpec(UArenaProgressionTestDelayedPassive::StaticClass(), Level));
					};
					DelayedStart = Grant(1);
					DelayedCancel = Grant(1);
					DelayedEnd = Grant(1);
					ImmediateStart = Grant(2);
					for (FGameplayAbilitySpecHandle Handle : {DelayedStart, DelayedCancel, DelayedEnd, ImmediateStart})
					{
						const FGameplayAbilitySpec* Spec = Authority->FindAbilitySpecFromHandle(Handle);
						if (!Test->TestTrue(TEXT("The server started each new passive"), Spec && Spec->IsActive() && Spec->GetPrimaryInstance()))
						{
							return true;
						}
					}
					CastChecked<UArenaProgressionTestDelayedPassive>(Authority->FindAbilitySpecFromHandle(DelayedEnd)->GetPrimaryInstance())->Finish();
					Next();
					return false;
				}
			case 1:
				{
					const FGameplayAbilitySpec* Visible = Owner->FindAbilitySpecFromHandle(ImmediateStart);
					if (!Visible || !Visible->IsActive())
					{
						Status = TEXT("Waiting for the unrelated ability to arrive and run");
						return false;
					}
					// End ran before the first delta. Cancel now, while the owner is waiting for this spec.
					FirstDeltaTime = Owner->GetWorld()->GetTimeSeconds();
					Authority->CancelAbilityHandle(DelayedCancel);
					Next();
					return false;
				}
			case 2:
				{
					// The next start arrives while the first is pending. Both must get their own replication window.
					if (Owner->GetWorld()->GetTimeSeconds() - FirstDeltaTime < 0.24)
					{
						return false;
					}
					LaterStart = Authority->GiveAbility(FGameplayAbilitySpec(UArenaProgressionTestDelayedPassive::StaticClass(), 1));
					for (FGameplayAbilitySpecHandle Handle : {DelayedStart, DelayedCancel, DelayedEnd})
					{
						Test->TestNull(TEXT("The first delta did not deliver the withheld spec"), Owner->FindAbilitySpecFromHandle(Handle));
						FGameplayAbilitySpec* Spec = Authority->FindAbilitySpecFromHandle(Handle);
						if (!Test->TestNotNull(TEXT("The delayed grant still exists on the server"), Spec))
						{
							return true;
						}
						Test->TestEqual(TEXT("Only the live activation remains on the server"), Spec->IsActive(), Handle == DelayedStart);
						Spec->Level = 2;
						Authority->MarkAbilitySpecDirty(*Spec);
					}
					Remote->GetArenaPlayerState()->ForceNetUpdate();
					Next();
					return false;
				}
			case 3:
				{
					if (!Owner->FindAbilitySpecFromHandle(DelayedStart) || Owner->GetWorld()->GetTimeSeconds() - FirstDeltaTime < 0.56)
					{
						return false;
					}
					Test->TestNull(TEXT("The second delta still omits the later grant"), Owner->FindAbilitySpecFromHandle(LaterStart));
					FGameplayAbilitySpec* Spec = Authority->FindAbilitySpecFromHandle(LaterStart);
					if (!Test->TestTrue(TEXT("The later grant is active on the server"), Spec && Spec->IsActive()))
					{
						return true;
					}
					Spec->Level = 2;
					Authority->MarkAbilitySpecDirty(*Spec);
					Remote->GetArenaPlayerState()->ForceNetUpdate();
					Next();
					return false;
				}
			case 4:
				{
					if (!Owner->FindAbilitySpecFromHandle(DelayedStart) || !Owner->FindAbilitySpecFromHandle(DelayedCancel) ||
						!Owner->FindAbilitySpecFromHandle(DelayedEnd) || !Owner->FindAbilitySpecFromHandle(LaterStart) || GetCurrentRunTime() - Since < 0.8)
					{
						Status = TEXT("Waiting for the last delta and the replication retry interval");
						return false;
					}
					for (FGameplayAbilitySpecHandle Handle : {DelayedStart, DelayedCancel, DelayedEnd, ImmediateStart, LaterStart})
					{
						FGameplayAbilitySpec* Spec = Owner->FindAbilitySpecFromHandle(Handle);
						const FGameplayAbilitySpec* ServerSpec = Authority->FindAbilitySpecFromHandle(Handle);
						if (!Test->TestTrue(TEXT("Both peers have a live instance"), Spec && Spec->GetPrimaryInstance() &&
							ServerSpec && ServerSpec->GetPrimaryInstance()))
						{
							return true;
						}
						const bool bActive = Handle == DelayedStart || Handle == ImmediateStart || Handle == LaterStart;
						const auto* Instance = CastChecked<UArenaProgressionTestDelayedPassive>(Spec->GetPrimaryInstance());
						Test->TestEqual(TEXT("The owner's complete activation history matches the server decision"), Instance->GetStartCount(), bActive ? 1 : 0);
						Test->TestEqual(TEXT("A delayed start runs once and never after cancellation or end"), int32(Spec->ActiveCount), bActive ? 1 : 0);
						if (bActive)
						{
							const FPredictionKey& Key = ServerSpec->GetPrimaryInstance()->GetCurrentActivationInfoRef().GetActivationPredictionKey();
							Test->TestTrue(TEXT("The owner used the exact authority confirmation"), Key.IsServerInitiatedKey() &&
								Spec->GetPrimaryInstance()->GetCurrentActivationInfoRef().GetActivationPredictionKey() == Key);
						}
						Test->AddInfo(FString::Printf(TEXT("Passive %s, activation count %d, expected %d, key %s"), *Handle.ToString(),
							Instance->GetStartCount(), bActive ? 1 : 0, *Spec->GetPrimaryInstance()->GetCurrentActivationInfoRef().GetActivationPredictionKey().ToString()));
						Authority->ClearAbility(Handle);
					}
					Next();
					return false;
				}
			default:
				return !Owner->FindAbilitySpecFromHandle(DelayedStart) && !Owner->FindAbilitySpecFromHandle(DelayedCancel) &&
					!Owner->FindAbilitySpecFromHandle(DelayedEnd) && !Owner->FindAbilitySpecFromHandle(ImmediateStart) &&
					!Owner->FindAbilitySpecFromHandle(LaterStart);
			}
		}

		bool CheckInventoryCommands(AArenaPlayerController* Remote, AArenaPlayerController* Local)
		{
			auto* Pawn = Remote->GetPawn<AArenaCharacter>();
			auto* Owner = Local->GetPawn<AArenaCharacter>();
			auto* Inventory = Remote->FindComponentByClass<UArenaInventoryManagerComponent>();
			auto* Replica = Local->FindComponentByClass<UArenaInventoryManagerComponent>();
			auto* ASC = Remote->GetArenaAbilitySystemComponent();
			auto* LocalASC = Local->GetArenaAbilitySystemComponent();
			if (!Inventory || !Replica || !ASC || !LocalASC || !UArenaAbilitySystemComponent::CanUseCombatInput(Pawn) ||
				!UArenaAbilitySystemComponent::CanUseCombatInput(Owner))
			{
				return false;
			}
			const double Wait = GetCurrentRunTime() - Since;
			const FGameplayTag Secondary = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special"));
			const FGameplayTag Dash = FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Dash"));
			const FGameplayTag Deploy = FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Deploy"));
			auto* Primary = UArenaShurikenItemInstance::Find(Pawn);
			auto* First = UArenaShurikenItemInstance::Find(Owner);
			auto* Tactical = UArenaGameplayAbility_GrenadeFire::FindSecondary(Pawn);
			auto* Second = UArenaGameplayAbility_GrenadeFire::FindSecondary(Owner);
			auto* Movement = Replica->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
			auto* Deployment = Replica->FindGrantedItem(TAG_LoadoutType_Ability_DeploymentAbility);
			Status = FString::Printf(TEXT("Direct grants %d/%d, shots %d, server and client ADS active %d/%d"),
				Inventory->GetAllItems().Num(), Replica->GetAllItems().Num(), Shots->Num(), Tactical && Tactical->IsActive(), Second && Second->IsActive());
			if (!Primary || !First || !Tactical || !Second)
			{
				return false;
			}

			const bool bCheckProxy = bDedicated && Stage >= 9 && Stage <= 12;
			AArenaCharacter* Proxy = bCheckProxy ? FindSimulatedPawn(Local) : nullptr;
			if (bCheckProxy && !Proxy)
			{
				Status = TEXT("Waiting for the second client's simulated pawn");
				return false;
			}

			switch (Stage)
			{
			case 0:
				{
					auto* Gear = Pawn->FindComponentByClass<UArenaEquipmentManagerComponent>();
					auto* Shop = Remote->GetArenaPlayerState()->GetProgression();
					if (!Gear || !Shop || !Shop->CanShop())
					{
						return false;
					}
					const auto* Tree = Shop->GetDefinition();
					const auto* DashNode = Tree->FindNode(TEXT("Dash"));
					const auto* ShieldNode = Tree->FindNode(TEXT("Shield"));
					const auto* Shield = Shop->Resolve(EArenaTalentSlot::Deployment, {TEXT("Shield")}).Deployment;
					Test->AddInfo(FString::Printf(TEXT("Remote owner %d, server %s, players %d"), Remote->GetArenaPlayerState()->GetPlayerId(),
						bDedicated ? TEXT("NM_DedicatedServer") : TEXT("NM_ListenServer"), Remote->GetWorld()->GetGameState()->PlayerArray.Num()));
					if (!Test->TestTrue(TEXT("Production skill items exist"), DashNode && ShieldNode && Shield && Shield->DeployActor))
					{
						return true;
					}
					MovementClass = DashNode->Item;
					DeploymentClass = ShieldNode->Item;
					ShieldClass = Shield->DeployActor;
					auto* Item = Inventory->TryGrantItem(MovementClass);
					FArenaMobilitySettings Settings;
					Settings.ReturnWindowSeconds = 1.5f;
					if (!Test->TestTrue(TEXT("Grant and configure all four slots independently of any purchase"),
						Item && Item->SetSkillSettings(Settings) && Inventory->TryGrantItem(DeploymentClass) && Shop->GetSnapshot().Owned.IsEmpty() &&
						Primary->SetCurrentGrenadeDef(Shop->Resolve(EArenaTalentSlot::Primary, {TEXT("Recall1"), TEXT("Recall2"), TEXT("Recall3")}).Grenade) &&
						Tactical->GetAssociatedItem()->SetCurrentGrenadeDef(Shop->Resolve(EArenaTalentSlot::Secondary, {TEXT("Air1"), TEXT("Air2")}).Grenade)))
					{
						return true;
					}
					Gear->DestroyComponent();
					Shop->DestroyComponent();
					Test->TestTrue(TEXT("Server has neither progression nor equipment after the grant"),
						!Remote->GetArenaPlayerState()->GetProgression() && !Pawn->FindComponentByClass<UArenaEquipmentManagerComponent>());
					Pawn->SetActorLocation(Pawn->GetActorLocation() + FVector(0, 0, 7500), false, nullptr, ETeleportType::TeleportPhysics);
					Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
					Pawn->GetCharacterMovement()->StopMovementImmediately();
					Next();
					return false;
				}
			case 1:
				if (!Movement || !Deployment || Wait < 0.6 || FVector::Dist(Owner->GetActorLocation(), Pawn->GetActorLocation()) > 200.0 ||
					First->GetCurrentGrenadeDef() != Primary->GetCurrentGrenadeDef() || Tactical->GetAssociatedItem()->GetCurrentGrenadeDef() !=
					Second->GetAssociatedItem()->GetCurrentGrenadeDef())
				{
					return false;
				}
				CheckCards(Local, Replica, false, false, true);
				Capture(Local->GetWorld(), TEXT("DirectInventory"));
				WatchProjectiles(Remote->GetWorld());
				Local->SetControlRotation(FRotator(10, 20, 0));
				Press(Local, TEXT("InputTag.Grenade.Primary"));
				Next();
				return false;
			case 2:
				if (!First->GetActiveShuriken() || First->GetCommand().Action != EArenaBladeAction::Recall || Wait < 0.5)
				{
					return false;
				}
				Test->TestTrue(TEXT("Remote primary is in flight and cooling"), Shots->Num() == 1 && ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1));
				Press(Local, TEXT("InputTag.Grenade.Primary"));
				Next();
				return false;
			case 3:
				if (First->GetCommand().Action != EArenaBladeAction::Bonus)
				{
					return false;
				}
				Press(Local, TEXT("InputTag.Grenade.Primary"));
				Next();
				return false;
			case 4:
				if (Shots->Num() < 2 || First->GetCommand().Action != EArenaBladeAction::Throw || Wait < 0.2)
				{
					return false;
				}
				Test->TestTrue(TEXT("Exactly one bonus on the original cooldown"), Shots->Num() == 2 && ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1));
				FuseStart = Remote->GetWorld()->GetTimeSeconds();
				Local->Input_AbilityInputTagPressed(Secondary);
				Next();
				return false;
			case 5:
				if (Wait < 0.3 || !ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2))
				{
					return false;
				}
				Local->Input_AbilityInputTagReleased(Secondary);
				Next();
				return false;
			case 6:
				if (Tactical->IsActive() || Second->IsActive() || !IsValid(Second->GetTacticalCommand().Target) ||
					Second->GetTacticalCommand().Action != EArenaTacticalAction::Suspend)
				{
					return false;
				}
				// The montage has ended on both peers. Deliver two presses for one command before any reply.
				for (int32 Attempt = 0; Attempt < 2; ++Attempt)
				{
					Press(Local, Secondary.GetTagName());
					LocalASC->ProcessAbilityInput(0.02f, false);
				}
				Next();
				return false;
			case 7:
				if (Wait < 0.45 || Second->GetTacticalCommand().Action != EArenaTacticalAction::Detonate)
				{
					return false;
				}
				Test->TestTrue(TEXT("Duplicate input suspends once without a rejected prediction"),
					Shots->Num() == 3 && IsValid(Tactical->GetTacticalCommand().Target) && Tactical->GetTacticalCommand().Target->IsSuspended() &&
					Second->GetCurrentActivationInfo().ActivationMode != EGameplayAbilityActivationMode::Rejected);
				CheckCooldown(Local->GetWorld(), TAG_GrenadeSlot_2);
				Capture(Local->GetWorld(), TEXT("DirectSuspend"));
				Press(Local, Secondary.GetTagName());
				Next();
				return false;
			case 8:
				if (Second->GetTacticalCommand().Action != EArenaTacticalAction::Throw || Tactical->GetTacticalCommand().Target)
				{
					return false;
				}
				Test->TestTrue(TEXT("Only the requested detonation destroys the projectile before timeout"),
					Shots->Num() == 3 && !(*Shots)[2].IsValid() && ASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2) &&
					Remote->GetWorld()->GetTimeSeconds() - FuseStart < Tactical->GetAssociatedItem()->GetCurrentGrenadeDef()->TimeBeforeExplosion);
				Remote->GetWorld()->RemoveOnActorSpawnedHandler(SpawnHandle);
				Next();
				return false;
			case 9:
				if (LocalASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2) || Wait < 3.0)
				{
					return false;
				}
				if (Proxy)
				{
					if (FVector::Dist2D(Proxy->GetActorLocation(), Pawn->GetActorLocation()) > 65.0)
					{
						return false;
					}
					const auto* ProxyASC = Proxy->GetArenaAbilitySystemComponent();
					Test->TestTrue(TEXT("The second client has no access to the other player's four grants"),
						!UArenaShurikenItemInstance::Find(Proxy) && !UArenaGameplayAbility_GrenadeFire::FindSecondary(Proxy) &&
						!CountInputs(ProxyASC, TEXT("InputTag.Grenade.Primary")) && !CountInputs(ProxyASC, TEXT("InputTag.Grenade.Special")) &&
						!CountInputs(ProxyASC, TEXT("InputTag.Mobility")) && !CountInputs(ProxyASC, TEXT("InputTag.Deploy")));
				}
				RollStart = Pawn->GetActorLocation();
				Press(Local, TEXT("InputTag.Mobility"));
				Next();
				return false;
			case 10:
				if (Proxy)
				{
					const double Distance = FVector::Dist2D(RollStart, Proxy->GetActorLocation());
					Status += FString::Printf(TEXT(", proxy dash distance %.1f"), Distance);
					if (Distance < 150.0)
					{
						return false;
					}
				}
				if (!UArenaGameplayAbility_Dash::CanReturnFromDash(Owner) || FVector::Dist2D(RollStart, Pawn->GetActorLocation()) < 200.0)
				{
					return false;
				}
				Press(Local, TEXT("InputTag.Mobility"));
				Next();
				return false;
			case 11:
				if (Proxy)
				{
					const double Distance = FVector::Dist2D(RollStart, Proxy->GetActorLocation());
					Status += FString::Printf(TEXT(", proxy return distance %.1f"), Distance);
					if (Distance > 65.0)
					{
						return false;
					}
				}
				if (UArenaGameplayAbility_Dash::CanReturnFromDash(Owner) || FVector::Dist2D(RollStart, Pawn->GetActorLocation()) > 65.0)
				{
					return false;
				}
				Test->TestTrue(TEXT("Returning preserves the movement cooldown"), ASC->HasMatchingGameplayTag(Dash));
				Press(Local, TEXT("InputTag.Deploy"));
				Next();
				return false;
			case 12:
				if (!Movement || !Deployment || !ASC->HasMatchingGameplayTag(Deploy) || !LocalASC->HasMatchingGameplayTag(Deploy))
				{
					return false;
				}
				{
					TActorIterator<AActor> ServerShield(Remote->GetWorld(), ShieldClass);
					TActorIterator<AActor> ClientShield(Local->GetWorld(), ShieldClass);
					if (!ServerShield || !ClientShield || ClientShield->GetInstigator() != Owner)
					{
						return false;
					}
					if (Proxy)
					{
						TActorIterator<AActor> ProxyShield(Proxy->GetWorld(), ShieldClass);
						if (!ProxyShield || ProxyShield->GetInstigator() != Proxy)
						{
							Status = TEXT("Waiting for the remote shield and its instigator on the second client");
							return false;
						}
						Test->AddInfo(TEXT("Non-owner observed dash, return and the same shield instigator without combat grants"));
					}
					Test->TestTrue(TEXT("The same player deployed the replicated shield"), ServerShield->GetInstigator() == Pawn);
				}
				CheckCards(Local, Replica, false, false, true, true);
				DashEffects = ASC->GetActiveEffects(FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(Dash)));
				DeployEffects = ASC->GetActiveEffects(FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(Deploy)));
				Test->TestTrue(TEXT("Exactly one cooldown per ability before removal"), DashEffects.Num() == 1 && DeployEffects.Num() == 1);
				OriginalMovement = Movement;
				OriginalDeployment = Deployment;
				Inventory->RemoveItemInstance(Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility));
				Inventory->RemoveItemInstance(Inventory->FindGrantedItem(TAG_LoadoutType_Ability_DeploymentAbility));
				Next();
				return false;
			case 13:
				if (Wait < 0.2 || Replica->GetAllItems().Num() != 2 || CountInputs(LocalASC, TEXT("InputTag.Mobility")) ||
					CountInputs(LocalASC, TEXT("InputTag.Deploy")))
				{
					return false;
				}
				CheckCards(Local, Replica, false, false, false, true);
				Capture(Local->GetWorld(), TEXT("SkillsEmpty"));
				if (!Test->TestTrue(TEXT("Regrant both skills without either component"),
					Inventory->TryGrantItem(MovementClass) && Inventory->TryGrantItem(DeploymentClass)))
				{
					return true;
				}
				Next();
				return false;
			case 14:
				if (!Movement || !Deployment || Wait < 0.25)
				{
					return false;
				}
				Test->TestTrue(TEXT("Replaced sources preserve both cooldowns"),
					Movement != OriginalMovement.Get() && Deployment != OriginalDeployment.Get() &&
					ASC->HasMatchingGameplayTag(Dash) && ASC->HasMatchingGameplayTag(Deploy) &&
					LocalASC->HasMatchingGameplayTag(Dash) && LocalASC->HasMatchingGameplayTag(Deploy));
				CheckCards(Local, Replica, false, false, true, true);
				CheckCooldown(Local->GetWorld(), TAG_LoadoutType_Ability_MovementAbility);
				CheckCooldown(Local->GetWorld(), TAG_LoadoutType_Ability_DeploymentAbility);
				Capture(Local->GetWorld(), TEXT("SkillsRegranted"));
				Press(Local, TEXT("InputTag.Mobility"));
				Press(Local, TEXT("InputTag.Deploy"));
				Next();
				return false;
			case 15:
			case 16:
				{
					const bool bDash = Stage == 15;
					const auto Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(bDash ? Dash : Deploy));
					const TArray<float> Remaining = LocalASC->GetActiveEffectsTimeRemaining(Query);
					if (Remaining.Num() != 1 || Remaining[0] > 2.0f)
					{
						return false;
					}
					Test->TestTrue(TEXT("A new item and a blocked press do not replace the original cooldown"),
						ASC->GetActiveEffects(Query) == (bDash ? DashEffects : DeployEffects));
					CheckCooldown(Local->GetWorld(), bDash ? TAG_LoadoutType_Ability_MovementAbility : TAG_LoadoutType_Ability_DeploymentAbility);
					Capture(Local->GetWorld(), bDash ? TEXT("RegrantedDashTimer") : TEXT("RegrantedDeployTimer"));
					Next();
					return false;
				}
			default:
				if (ASC->HasMatchingGameplayTag(Dash) || ASC->HasMatchingGameplayTag(Deploy) ||
					LocalASC->HasMatchingGameplayTag(Dash) || LocalASC->HasMatchingGameplayTag(Deploy))
				{
					return false;
				}
				CheckCards(Local, Replica, false, false, true);
				Capture(Local->GetWorld(), TEXT("SkillsReady"));
				return true;
			}
		}

		bool CheckCardLifecycle(AArenaPlayerController* Host, AArenaPlayerController* Remote, AArenaPlayerController* Local, double Wait)
		{
			auto* Inventory = Remote->FindComponentByClass<UArenaInventoryManagerComponent>();
			const auto* Replica = Local->FindComponentByClass<UArenaInventoryManagerComponent>();
			APawn* Pawn = Remote->GetPawn();
			APawn* Owner = Local->GetPawn();
			auto* Gear = Pawn ? Pawn->FindComponentByClass<UArenaEquipmentManagerComponent>() : nullptr;
			const auto* LocalGear = Owner ? Owner->FindComponentByClass<UArenaEquipmentManagerComponent>() : nullptr;
			const auto* ASC = Remote->GetArenaAbilitySystemComponent();
			const auto* LocalASC = Local->GetArenaAbilitySystemComponent();
			if (!IsValid(Inventory) || !IsValid(Replica) || !IsValid(Gear) || !IsValid(LocalGear) || !IsValid(ASC) || !IsValid(LocalASC))
			{
				Status += TEXT(" waiting for inventory, gear and ASC");
				return false;
			}
			if (Stage != 0 && !Test->TestTrue(TEXT("The same pawn keeps its HUD throughout removal and regrant"),
				Pawn == CardPawn.Get() && Owner == CardOwner.Get()))
			{
				return true;
			}
			auto* Primary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade);
			auto* Secondary = Inventory->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade);
			auto* First = Replica->FindGrantedItem(TAG_LoadoutType_Grenade_PrimaryGrenade);
			auto* Second = Replica->FindGrantedItem(TAG_LoadoutType_Grenade_SecondaryGrenade);
			const auto* Proxy = FindHostProxy(Local->GetWorld(), Host->GetArenaPlayerState()->GetPlayerId());
			auto HandMatches = [](const APawn* Character, FName Socket, bool bHidden)
			{
				if (!IsValid(Character))
				{
					return false;
				}
				TArray<AActor*> Actors;
				Character->GetAttachedActors(Actors);
				for (const AActor* Actor : Actors)
				{
					if (Actor->GetAttachParentSocketName() == Socket)
					{
						const auto* Mesh = Actor->FindComponentByClass<UStaticMeshComponent>();
						return Mesh && Mesh->bHiddenInGame == bHidden;
					}
				}
				return false;
			};
			const bool bGranted = Primary && Secondary && First && Second;
			const auto Cooldowns = ASC->GetActiveEffects(FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(TAG_GrenadeSlot_1)));
			Status += FString::Printf(TEXT(" server grants=%s/%s client grants=%s/%s equipment=%d cooldowns=%d"),
				*GetNameSafe(Primary), *GetNameSafe(Secondary), *GetNameSafe(First), *GetNameSafe(Second),
				LocalGear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass()).Num(), Cooldowns.Num());
			switch (Stage)
			{
			case 0:
				if (!bGranted || LocalGear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass()).Num() != 2)
				{
					return false;
				}
				CardPawn = Pawn;
				CardOwner = Owner;
				OriginalPrimary = First;
				OriginalSecondary = Second;
				CheckCards(Local, Replica, false, false);
				Capture(Local->GetWorld(), TEXT("CardsInitial"));
				Gear->UnequipAll();
				Next();
				return false;
			case 1:
				if (!LocalGear->GetEquipmentInstancesOfType(UArenaEquipmentInstance::StaticClass()).IsEmpty())
				{
					return false;
				}
				Test->TestTrue(TEXT("Removing only cosmetics keeps both original item sources"), bGranted &&
					First == OriginalPrimary.Get() && Second == OriginalSecondary.Get());
				CheckCards(Local, Replica, false, false);
				Capture(Local->GetWorld(), TEXT("CardsNoCosmetics"));
				Press(Local, TEXT("InputTag.Grenade.Primary"));
				Next();
				return false;
			case 2:
				if (!bGranted || Cooldowns.Num() != 1 || !LocalASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1) || ASC->IsUsingItemAbility())
				{
					return false;
				}
				CardCooldown = Cooldowns[0];
				CheckCards(Local, Replica, false, true);
				Inventory->RemoveItemInstance(Primary);
				Inventory->RemoveItemInstance(Secondary);
				Next();
				return false;
			case 3:
				if (!Replica->GetAllItems().IsEmpty() || CountInputs(LocalASC, TEXT("InputTag.Grenade.Primary")) ||
					CountInputs(LocalASC, TEXT("InputTag.Grenade.Special")))
				{
					return false;
				}
				// Capture on the next update, after the client has painted the inventory change.
				Next();
				return false;
			case 4:
				Test->TestTrue(TEXT("Empty grenade slots keep the original cooldown"), Cooldowns.Num() == 1 && Cooldowns[0] == CardCooldown);
				CheckCards(Local, Replica, true, true);
				CheckCooldown(Local->GetWorld(), TAG_GrenadeSlot_1, /*bExpectLocked=*/true);
				Capture(Local->GetWorld(), TEXT("CardsEmpty"));
				Primary = Inventory->TryGrantItem(Inventory->StartingLoadout.PrimaryItem);
				Secondary = Inventory->TryGrantItem(Inventory->StartingLoadout.SecondaryItem);
				if (!Test->TestNotNull(TEXT("Regrant primary"), Primary) || !Test->TestNotNull(TEXT("Regrant secondary"), Secondary))
				{
					return true;
				}
				Next();
				return false;
			case 5:
				if (!bGranted || !HandMatches(Owner, TEXT("Toss_l"), true) || !HandMatches(Owner, TEXT("Toss_r"), false))
				{
					return false;
				}
				Next();
				return false;
			case 6:
				Test->TestTrue(TEXT("Fresh item sources keep the original cooldown"), bGranted && First != OriginalPrimary.Get() &&
					Second != OriginalSecondary.Get() && Cooldowns.Num() == 1 && Cooldowns[0] == CardCooldown);
				CheckCards(Local, Replica, false, true);
				CheckCooldown(Local->GetWorld(), TAG_GrenadeSlot_1);
				Capture(Local->GetWorld(), TEXT("CardsRegranted"));
				Next();
				return false;
			case 7:
				if (!Cooldowns.IsEmpty() || LocalASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1) ||
					!HandMatches(Owner, TEXT("Toss_l"), false) || !HandMatches(Proxy, TEXT("Toss_r"), false))
				{
					return false;
				}
				Press(Local, TEXT("InputTag.Grenade.Primary"));
				Host->Input_AbilityInputTagPressed(ArenaGameplayTags::InputTag_GrenadeSpecial);
				Next();
				return false;
			case 8:
				if (Wait < 0.4 || !HandMatches(Owner, TEXT("Toss_l"), true))
				{
					return false;
				}
				Test->TestTrue(TEXT("The server and owner agree on the released hand"),
					HandMatches(Pawn, TEXT("Toss_l"), true) && HandMatches(Pawn, TEXT("Toss_r"), false) &&
					HandMatches(Owner, TEXT("Toss_r"), false));
				Test->TestTrue(TEXT("The other player still holds a cooking grenade"),
					Host->GetArenaAbilitySystemComponent()->HasMatchingGameplayTag(TAG_GrenadeSlot_2) && HandMatches(Proxy, TEXT("Toss_r"), false));
				Host->Input_AbilityInputTagReleased(ArenaGameplayTags::InputTag_GrenadeSpecial);
				Next();
				return false;
			case 9:
				if (!HandMatches(Proxy, TEXT("Toss_r"), true))
				{
					return false;
				}
				Test->TestTrue(TEXT("The simulated proxy only loses its grenade"), HandMatches(Proxy, TEXT("Toss_l"), false));
				Next();
				return false;
			default:
				return !Host->GetArenaAbilitySystemComponent()->HasMatchingGameplayTag(TAG_GrenadeSlot_2) &&
					HandMatches(Proxy, TEXT("Toss_r"), false) && HandMatches(Owner, TEXT("Toss_l"), false);
			}
		}

		void CheckChamberEffect(const UAbilitySystemComponent* ASC) const
		{
			const FGameplayTag ShopTag = ArenaGameplayTags::Gameplay_Progression_CanShop;
			Test->TestEqual(TEXT("The room grants the shop tag exactly once"), ASC->GetTagCount(ShopTag), 1);
			Test->TestEqual(TEXT("The room activates one talent hint cue"), ASC->GetTagCount(TalentHintCue()), 1);
			const FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(ShopTag));
			const TArray<FActiveGameplayEffectHandle> Active = ASC->GetActiveEffects(Query);
			if (!Test->TestEqual(TEXT("One active GE grants the chamber shop tag"), Active.Num(), 1))
			{
				return;
			}
			const FActiveGameplayEffect* Effect = ASC->GetActiveGameplayEffect(Active[0]);
			Test->TestTrue(TEXT("Both tags come from the production chamber GE"),
				Effect && Effect->Spec.Def && Effect->Spec.Def->GetClass()->GetFName() == TEXT("GE_RespawnChamber_C") &&
				Effect->Spec.Def->GetGrantedTags().HasTagExact(TAG_Gameplay_DamageImmunity));
		}

		void SetMenuKey(AArenaPlayerController* Local, EInputEvent Event, const FKey& Key = EKeys::H)
		{
			Local->InputKey(FInputKeyEventArgs(Local->GetWorld()->GetGameViewport()->Viewport, FInputDeviceId::CreateFromInternalId(0),
				Key, Event, FPlatformTime::Cycles64()));
			bMenuKeyDown = Event == IE_Pressed;
		}

		void RequestBounce(UArenaProgressionComponent* Shop)
		{
			BounceResult.Reset();
			if (!ObservedShop.IsValid())
			{
				ObservedShop = Shop;
				PurchaseHook = Shop->OnPurchaseCompleted.AddLambda([this](FName Id, EArenaPurchaseResult Result)
				{
					if (Id == TEXT("Bounce1"))
					{
						BounceResult = Result;
					}
				});
			}
			Shop->RequestPurchase(TEXT("Bounce1"));
		}

		void WatchProjectiles(UWorld* Server, APawn* RelativeTo = nullptr)
		{
			Origins->Reset();
			const TWeakObjectPtr<APawn> Thrower = RelativeTo;
			SpawnHandle = Server->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateLambda([Tracked = Shots, Starts = Origins, Thrower](AActor* Actor)
			{
				if (auto* Grenade = Cast<AArenaGrenadeBase>(Actor))
				{
					Tracked->Add(Grenade);
					const FVector Origin = Grenade->GetActorLocation();
					Starts->Add(Thrower.IsValid() ? Thrower->GetActorTransform().InverseTransformPosition(Origin) : Origin);
				}
			}));
		}

		bool IsVolleyInFlight() const
		{
			// The 15 m/s fan needs 1.67 simulation seconds after spawning. Wall time since the
			// client's input also includes the RPC and montage, especially at low PIE frame rates.
			for (const TWeakObjectPtr<AArenaGrenadeBase>& Shot : *Shots)
			{
				const auto* Blade = Cast<AArenaReturningShuriken>(Shot.Get());
				if (Blade && !Blade->IsStuck() && Blade->GetGameTimeSinceCreation() < 2.0f)
				{
					return true;
				}
			}
			return false;
		}

		bool CheckUpgrades(AArenaPlayerController* Host, AArenaPlayerController* Remote, AArenaPlayerController* Local, bool bReady, double Wait)
		{
			UWorld* Server = Host->GetWorld();
			UWorld* Client = Local->GetWorld();
			UArenaProgressionComponent* ServerShop = Remote->GetArenaPlayerState()->GetProgression();
			UArenaProgressionComponent* ClientShop = Local->GetArenaPlayerState()->GetProgression();
			UArenaProgressionComponent* HostShop = Host->GetArenaPlayerState()->GetProgression();
			const FArenaProgressionSnapshot& Owner = ClientShop->GetSnapshot();
			const FArenaProgressionSnapshot& Authority = ServerShop->GetSnapshot();
			UArenaAbilitySystemComponent* RemoteASC = Remote->GetArenaAbilitySystemComponent();
			UArenaAbilitySystemComponent* HostASC = Host->GetArenaAbilitySystemComponent();
			auto* Pawn = Remote->GetPawn<AArenaCharacter>();
			auto* Other = Host->GetPawn<AArenaCharacter>();
			const FGameplayTag Secondary = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Special"));
			if (Stage == 30)
			{
				const AArenaGameState* Game = Client->GetGameState<AArenaGameState>();
				if (!Game || !Game->GetMatchFinaleData().bActive || Wait < 7.3)
				{
					return false;
				}
				const FArenaMatchFinaleData& Result = Game->GetMatchFinaleData();
				Test->TestTrue(TEXT("The normal target score still ends the two-player match at ten to nine"),
					FMath::Max(Result.RedScore, Result.BlueScore) == 10 && FMath::Min(Result.RedScore, Result.BlueScore) == 9);
				Test->TestEqual(TEXT("The kill leader includes the deciding elimination"), Result.MostKills.Count, 10);
				Test->TestTrue(TEXT("The client receives the winning player's frozen name"),
					Result.MostKills.Leaders.Num() == 1 && Result.MostKills.Leaders[0].Name == Remote->GetArenaPlayerState()->GetPlayerName()
					&& Result.MostKills.Leaders[0].PlayerId == Remote->GetArenaPlayerState()->GetPlayerId());
				Test->TestEqual(TEXT("Enemy eliminations remain distinct from team kills"), Result.MostTeamKills.Count, 0);
				Test->TestEqual(TEXT("The client who made the tenth elimination wins"), Result.WinningTeamId,
					Server->GetSubsystem<UArenaTeamSubsystem>()->FindTeamFromObject(Remote));
				Test->TestTrue(TEXT("The deciding kill was credited before the finale"), Authority.Balance == 2 && Owner.Balance == 2 &&
					HostShop->GetSnapshot().Balance == 1);
				Test->TestTrue(TEXT("Neither side can shop during the finale"), !ServerShop->CanShop() && !ClientShop->CanShop() && !HostShop->CanShop());
				Press(Local, TEXT("InputTag.OpenLoadoutMenu"));
				Next(31);
				return false;
			}
			if (Stage == 31)
			{
				if (Wait < 0.25)
				{
					return false;
				}
				Test->TestNull(TEXT("H cannot cover the result"), Active<UArenaTalentScreen>(Client));
				Test->TestFalse(TEXT("H cannot activate the menu during the finale"), IsTalentTreeActive(Local->GetArenaAbilitySystemComponent()));
				Capture(Client, TEXT("Finale"));
				Next(32);
				return false;
			}
			if (Stage == 32)
			{
				const AArenaGameState* Game = Client->GetGameState<AArenaGameState>();
				if (!Game || Game->GetMatchFinaleStage() != EArenaMatchFinaleStage::PlayerStats || Game->GetMatchFinaleStageElapsedSeconds() < 2.0f)
				{
					return false;
				}
				int32 Screens = 0;
				for (TObjectIterator<UArenaMatchFinaleWidget> It; It; ++It)
				{
					if ((It->GetWorld() == Client || It->GetWorld() == Server) && It->IsInViewport())
					{
						++Screens;
						const bool bWon = It->GetWorld() == Client;
						Test->TestEqual(TEXT("Local outcome on the stats screen"), It->GetOutcome(), bWon ? EArenaMatchOutcome::Victory : EArenaMatchOutcome::Defeat);
						const UTextBlock* Kills = Cast<UTextBlock>(It->GetWidgetFromName(TEXT("KillsText")));
						const UTextBlock* Deaths = Cast<UTextBlock>(It->GetWidgetFromName(TEXT("DeathsText")));
						Test->TestTrue(TEXT("The stats page includes the decisive kill and death"),
							Kills && Deaths && Kills->GetText().EqualTo(FText::AsNumber(bWon ? 10 : 9)) && Deaths->GetText().EqualTo(FText::AsNumber(bWon ? 9 : 10)));
					}
				}
				Test->TestEqual(TEXT("Both players see their statistics"), Screens, 2);
				Capture(Client, TEXT("VictoryStats"));
				Capture(Server, TEXT("DefeatStats"));
				PreviousServer = Server;
				Next(33);
				return false;
			}
			if (Stage == 34)
			{
				if (!bReady || Server == PreviousServer.Get() || Server->IsInSeamlessTravel() || Client->IsInSeamlessTravel() ||
					!ServerShop->CanShop() || !ClientShop->CanShop() || !HostShop->CanShop() ||
					CountInputs(Local->GetArenaAbilitySystemComponent(), TEXT("InputTag.Grenade.Primary")) != 1 || Wait < 4.0)
				{
					return false;
				}
				if (!HasStartingGrants(Local))
				{
					Status += TEXT(" waiting for both starting item sources after lobby return");
					return false;
				}
				Test->TestTrue(TEXT("The new round has only its own two grenade sources"),
					HasStartingGrants(Host) && HasStartingGrants(Remote) && HasCurrentGrenades(Local, ClientShop));
				Test->TestTrue(TEXT("New match clears both builds and wallets"),
					Authority.Balance == 0 && Owner.Balance == 0 && HostShop->GetSnapshot().Balance == 0 &&
					Authority.Owned.IsEmpty() && Owner.Owned.IsEmpty() && HostShop->GetSnapshot().Owned.IsEmpty());
				CheckChamberEffect(RemoteASC);
				for (const UAbilitySystemComponent* ASC : {RemoteASC, HostASC, Local->GetArenaAbilitySystemComponent()})
				{
					Test->TestEqual(TEXT("New match starts without mobility"), CountInputs(ASC, TEXT("InputTag.Mobility")), 0);
					Test->TestEqual(TEXT("New match starts without a deployment"), CountInputs(ASC, TEXT("InputTag.Deploy")), 0);
				}
				return true;
			}
			if (!bReady)
			{
				return false;
			}

			if (bFullKit && Stage >= 2)
			{
				return CheckFullKit(Host, Remote, Local, Wait);
			}
			const auto* OwnerPrimary = UArenaShurikenItemInstance::Find(Owner.Avatar);
			const auto* ServerPrimary = UArenaShurikenItemInstance::Find(Pawn);
			if (!OwnerPrimary || !ServerPrimary)
			{
				return false;
			}
			switch (Stage)
			{
			case 0:
				{
					if (Wait < 0.4 || OldPawn.Get() == Pawn || OldHost.Get() == Other || Owner.Balance != Trades * 3 + Losses)
					{
						return false;
					}
					if (Trades == 0 && !Test->TestTrue(TEXT("New match starts empty"), Owner.Owned.IsEmpty() && Authority.Balance == 0))
					{
						return true;
					}
					if (bFullKit && Trades == 0)
					{
						int32 Goal = 0;
						for (const UActorComponent* Component : Server->GetGameState()->GetComponents())
						{
							if (Component && Component->GetClass()->GetFName() == TEXT("B_ArenaDeathMatchScoring_C"))
							{
								if (const FIntProperty* TargetScore = FindFProperty<FIntProperty>(Component->GetClass(), TEXT("TargetScore")))
								{
									Goal = TargetScore->GetPropertyValue_InContainer(Component);
								}
							}
						}
						Test->AddInfo(FString::Printf(TEXT("Natural target score with three players after warmup: %d"), Goal));
						if (!Test->TestEqual(TEXT("Production blueprint chose the three-player goal"), Goal, 20))
						{
							return true;
						}
					}
					if (bFullKit && Trades == 11)
					{
						if (!ClientShop->CanShop() || !ServerShop->CanShop())
						{
							return false;
						}
						if (Losses < 2)
						{
							OldPawn = Pawn;
							OldHost.Reset();
							Evacuate(Pawn);
							Next();
							return false;
						}
						Test->TestEqual(TEXT("Eleven kills and thirteen deaths award exactly 35 points"), Authority.Balance, 35);
						Test->TestEqual(TEXT("Thirteen kills and eleven deaths award exactly 37 points"), HostShop->GetSnapshot().Balance, 37);
						Press(Local, TEXT("InputTag.OpenLoadoutMenu"));
						Next(2);
						return false;
					}
					if (!bFullKit && Trades == 9)
					{
						if (!ClientShop->CanShop() || !HostShop->CanShop())
						{
							return false;
						}
						Test->TestEqual(TEXT("Nine trades pay 27 points to each player"), Authority.Balance, 27);
						for (FName Id : HostBuild)
						{
							HostShop->RequestPurchase(Id);
						}
						Test->TestTrue(TEXT("Host purchased a different loadout"), HostShop->GetSnapshot().Owned == HostBuild && HostShop->GetSnapshot().Balance == 0);
						Next(2);
						return false;
					}
					OldPawn = Pawn;
					OldHost = Other;
					Evacuate(Pawn);
					Evacuate(Other);
					Next();
					return false;
				}
			case 1:
				{
					const bool bTrade = !bFullKit || Trades < 11;
					if (RemoteASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity) || (bTrade && HostASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity)))
					{
						return false;
					}
					if (bTrade)
					{
						Eliminate(RemoteASC, HostASC);
						++Trades;
					}
					else
					{
						++Losses;
					}
					Eliminate(HostASC, RemoteASC);
					Next(0);
					return false;
				}
			case 2:
				{
					if (RequestIndex != Owner.Owned.Num())
					{
						return false;
					}
					if (RequestIndex < RemoteBuild.Num())
					{
						// Two reliable requests with the same revision cannot both spend, even on a legal successor.
						ClientShop->RequestPurchase(RemoteBuild[RequestIndex]);
						if (RequestIndex == 0)
						{
							ClientShop->RequestPurchase(RemoteBuild[1]);
						}
						++RequestIndex;
						return false;
					}
					Test->TestTrue(TEXT("Owning client purchased through the replicated account"), Owner.Owned == RemoteBuild && Owner.Balance == 0);
					Test->TestTrue(TEXT("Server agrees on all four slots"), Authority.Owned == RemoteBuild && Authority.Balance == 0);
					Test->TestEqual(TEXT("No duplicate movement grants after nine deaths"), CountInputs(RemoteASC, TEXT("InputTag.Mobility")), 1);
					Test->TestEqual(TEXT("One summon grant"), CountInputs(RemoteASC, TEXT("InputTag.Deploy")), 1);
					Test->TestTrue(TEXT("Slot overrides are per player"), ServerShop->Resolve(EArenaTalentSlot::Primary).Grenade->BurstFireCount == 3 &&
						HostShop->Resolve(EArenaTalentSlot::Primary).Grenade->SpreadFireCount == 4);
					Press(Local, TEXT("InputTag.OpenLoadoutMenu"));
					Next();
					return false;
				}
			case 3:
				{
					if (Wait < 0.7 || !Active<UArenaTalentScreen>(Client))
					{
						return false;
					}
					Capture(Client, TEXT("Upgraded"));
					Press(Local, TEXT("InputTag.OpenLoadoutMenu"));
					// PostProcessInput dispatches the second press to the active spec.
					Next(103);
					return false;
				}
			case 103:
				{
					if (Wait < 0.3)
					{
						return false;
					}
					Test->TestNull(TEXT("H closes the menu without leaving the chamber"), Active<UArenaTalentScreen>(Client));
					Test->TestFalse(TEXT("Second H ends the local ability"), IsTalentTreeActive(Local->GetArenaAbilitySystemComponent()));
					Test->TestTrue(TEXT("Manual close restores combat input and preserves shopping permission"),
						UArenaAbilitySystemComponent::CanUseCombatInput(Owner.Avatar) && ClientShop->CanShop());
					// Use open space above the actual level for unobstructed flight and catch checks.
					RoomPoint = Pawn->GetActorLocation();
					Pawn->SetActorLocation(RoomPoint + FVector(0, 0, 7500), false, nullptr, ETeleportType::TeleportPhysics);
					Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
					Pawn->GetCharacterMovement()->StopMovementImmediately();
					Next(4);
					return false;
				}
			case 4:
				{
					if (Wait < 0.7 || ClientShop->CanShop() || FVector::Dist(Owner.Avatar->GetActorLocation(), Pawn->GetActorLocation()) > 200.0)
					{
						return false;
					}
					Test->TestTrue(TEXT("Both players' item instances match their builds after purchases"),
						HasCurrentGrenades(Remote, ServerShop) && HasCurrentGrenades(Local, ClientShop) && HasCurrentGrenades(Host, HostShop));
					Capture(Client, TEXT("Equipped"));
					WatchProjectiles(Server);
					Local->SetControlRotation(FRotator(5, 10, 0));
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
			case 5:
				{
					if (Shots->IsEmpty() || !(*Shots)[0].IsValid())
					{
						return false;
					}
					Local->SetControlRotation(FRotator(5, 65, 0));
					Next();
					return false;
				}
			case 6:
				{
					if (Shots->Num() < 3 || !OwnerPrimary->GetActiveShuriken() || Wait < 1.9 || IsVolleyInFlight())
					{
						return false;
					}
					CheckCooldown(Client, TAG_GrenadeSlot_1);
					Test->TestTrue(TEXT("Owner is prompted to recall"), OwnerPrimary->GetCommand().Action == EArenaBladeAction::Recall);
					Test->TestTrue(TEXT("Recall outside the chamber needs no talent widget"), FindHintWidgets(Local).IsEmpty());
					const auto* Label = FindCombatAction(Local);
					Test->TestTrue(TEXT("Recall still shows a combat hint outside the chamber"), Label && !Label->GetText().IsEmpty());
					Capture(Client, TEXT("Recall"));
					Test->TestEqual(TEXT("Burst has exactly three blades"), Shots->Num(), 3);
					for (const TWeakObjectPtr<AArenaGrenadeBase>& Shot : *Shots)
					{
						auto* Blade = Cast<AArenaReturningShuriken>(Shot.Get());
						if (!Test->TestTrue(TEXT("Each burst projectile parks for manual recall"), Blade && Blade->IsStuck()))
						{
							return true;
						}
					}
					Test->TestTrue(TEXT("Later burst shots are independently aimed"),
						FVector::DotProduct((*Shots)[0]->GetActorForwardVector(), (*Shots)[2]->GetActorForwardVector()) < 0.9);
					// Keep the blades parked while exercising the two independent prompts.
					RemoteASC->AddGameplayCue(TalentHintCue());
					RemoteASC->AddLooseGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanShop, 1, EGameplayTagReplicationState::TagOnly);
					Next(61);
					return false;
				}
			case 61:
				{
					if (!ClientShop->CanShop() || Wait < 0.4)
					{
						return false;
					}
					const auto* Action = FindCombatAction(Local);
					const auto* Balance = FindChargeText(Local);
					Test->TestTrue(TEXT("A live recall and the talent balance are visible together"),
						Action && !Action->GetText().IsEmpty() && ShowsCharge(Local, Owner.Balance) && ShowsTalentShortcut(Local, EKeys::H));
					if (Action && Balance && FApp::CanEverRender())
					{
						const auto& Upper = Action->GetCachedGeometry();
						Test->TestTrue(TEXT("Combat action stays above the talent panel"),
							Upper.GetAbsolutePosition().Y + Upper.GetAbsoluteSize().Y < Balance->GetCachedGeometry().GetAbsolutePosition().Y);
					}
					Capture(Client, TEXT("RecallAndTalents"));
					RemoteASC->RemoveGameplayCue(TalentHintCue());
					RemoteASC->RemoveLooseGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanShop, 1, EGameplayTagReplicationState::TagOnly);
					Next();
					return false;
				}
			case 62:
				{
					if (ClientShop->CanShop() || Wait < 0.3)
					{
						return false;
					}
					Test->TestTrue(TEXT("Removing the talent cue leaves the live recall intact"),
						FindHintWidgets(Local).IsEmpty() && FindCombatAction(Local) && OwnerPrimary->GetCommand().Action == EArenaBladeAction::Recall);
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next(7);
					return false;
				}
			case 7:
				{
					if (ServerPrimary->GetCommand().Action != EArenaBladeAction::Bonus || OwnerPrimary->GetCommand().Action != EArenaBladeAction::Bonus || OwnerPrimary->GetActiveShuriken())
					{
						return false;
					}
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
			case 8:
				{
					if (Wait < 0.25 || Shots->Num() < 4)
					{
						return false;
					}
					Test->TestTrue(TEXT("One bonus after the whole burst, non-returning"), Shots->Num() == 4 && ServerPrimary->GetCommand().Action != EArenaBladeAction::Bonus && !ServerPrimary->GetActiveShuriken() &&
						(*Shots)[3].IsValid() && (*Shots)[3]->GetGrenadeDefinitionData() == ServerShop->Resolve(EArenaTalentSlot::Primary, {}).Grenade);
					Next(81);
					return false;
				}
				case 81:
				{
					if (RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1) || Local->GetArenaAbilitySystemComponent()->HasMatchingGameplayTag(TAG_GrenadeSlot_1))
					{
						return false;
					}
					Local->SetControlRotation(FRotator(25, 45, 0));
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
				case 82:
				{
					if (Shots->Num() < 5 || OwnerPrimary->GetCommand().Action != EArenaBladeAction::Recall)
					{
						return false;
					}
					Test->AddInfo(FString::Printf(TEXT("Mid-burst recall requested at %d shots, server frame %.3f s"),
						Shots->Num(), Server->GetDeltaSeconds()));
					Test->TestTrue(TEXT("Recall input occurs before the burst ends"), Shots->Num() < 7);
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
				case 83:
				{
					if (Wait < 0.8 || OwnerPrimary->GetCommand().Action != EArenaBladeAction::Bonus)
					{
						return false;
					}
					Test->AddInfo(FString::Printf(TEXT("Mid-burst catch at %d shots, first alive %d, last alive %d, server frame %.3f s"),
						Shots->Num(), Shots->IsValidIndex(4) && (*Shots)[4].IsValid(), Shots->IsValidIndex(6) && (*Shots)[6].IsValid(),
						Server->GetDeltaSeconds()));
					Test->TestTrue(TEXT("Mid-burst recall catches the first blade while the other shots keep their definition"),
						Shots->Num() == 7 && !(*Shots)[4].IsValid() && (*Shots)[6].IsValid() &&
						(*Shots)[6]->GetGrenadeDefinitionData() == ServerShop->Resolve(EArenaTalentSlot::Primary).Grenade);
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
				case 84:
				{
					if (Shots->Num() < 8 || OwnerPrimary->GetCommand().Action != EArenaBladeAction::Recall)
					{
						return false;
					}
					Test->TestTrue(TEXT("Bonus wins over recalling the rest without restarting the cooldown"),
						Shots->Num() == 8 && RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_1) && ServerPrimary->GetActiveShuriken() &&
						ServerPrimary->GetCommand().Action == EArenaBladeAction::Recall);
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
				case 85:
				{
					if (ServerPrimary->GetActiveShuriken() || OwnerPrimary->GetActiveShuriken() || Wait < 0.2)
					{
						return false;
					}
					Test->TestTrue(TEXT("Later catches yield no second bonus"), ServerPrimary->GetCommand().Action != EArenaBladeAction::Bonus && Shots->Num() == 8);
					Shots->SetNum(4);
					Origins->SetNum(4);
					Local->Input_AbilityInputTagPressed(Secondary);
					Next(9);
					return false;
				}
			case 9:
				{
					if (Wait < 0.55 || !RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2))
					{
						return false;
					}
					Local->Input_AbilityInputTagReleased(Secondary);
					Next();
					return false;
				}
			case 10:
				{
					const auto* Ability = UArenaGameplayAbility_GrenadeFire::FindSecondary(Owner.Avatar);
					if (Shots->Num() < 5 || !Ability || !IsValid(Ability->GetTacticalCommand().Target) ||
						Ability->GetTacticalCommand().Action != EArenaTacticalAction::Suspend)
					{
						return false;
					}
					// Process two distinct presses before any response can reach this client.
					for (int32 Attempt = 0; Attempt < 2; ++Attempt)
					{
						Press(Local, Secondary.GetTagName());
						Local->GetArenaAbilitySystemComponent()->ProcessAbilityInput(0.02f, false);
					}
					Next();
					return false;
				}
			case 11:
				{
					auto* Grenade = Cast<AArenaTacticalGrenade>((*Shots)[4].Get());
					const auto* Ability = UArenaGameplayAbility_GrenadeFire::FindSecondary(Owner.Avatar);
					if (!Grenade || !Grenade->IsSuspended() || Wait < 1.1 || !Ability || !IsValid(Ability->GetTacticalCommand().Target) ||
						Ability->GetTacticalCommand().Action != EArenaTacticalAction::Detonate)
					{
						return false;
					}
					Test->TestEqual(TEXT("Duplicate suspend input never detonates or starts another throw"), Shots->Num(), 5);
					CheckCooldown(Client, TAG_GrenadeSlot_2);
					Capture(Client, TEXT("Suspend"));
					Press(Local, Secondary.GetTagName());
					Next();
					return false;
				}
			case 12:
				{
					if ((*Shots)[4].IsValid() || Wait < 0.25)
					{
						return false;
					}
					Test->TestTrue(TEXT("Remote detonation before original deadline"), RemoteASC->HasMatchingGameplayTag(TAG_GrenadeSlot_2));
					Server->RemoveOnActorSpawnedHandler(SpawnHandle);
					RollStart = Pawn->GetActorLocation();
					Press(Local, TEXT("InputTag.Mobility"));
					Next();
					return false;
				}
			case 13:
				{
					if (FVector::Dist2D(Pawn->GetActorLocation(), RollStart) < 200 || Wait < 0.4)
					{
						return false;
					}
					Test->TestTrue(TEXT("Predicted dash window is visible"), UArenaGameplayAbility_Dash::CanReturnFromDash(Owner.Avatar));
					CheckCooldown(Client, TAG_LoadoutType_Ability_MovementAbility);
					Press(Local, TEXT("InputTag.Mobility"));
					Next();
					return false;
				}
			case 14:
				{
					// Sample the warp immediately. A mid-air dash resumes falling after the teleport.
					bServerReturned |= FVector::Dist(Pawn->GetActorLocation(), RollStart) < 65.0;
					if (!bServerReturned || FVector::Dist2D(Owner.Avatar->GetActorLocation(), RollStart) > 65.0)
					{
						return false;
					}
					Test->TestTrue(TEXT("Predicted dash returned and retained its cooldown"), RemoteASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Dash"))));
					Test->TestFalse(TEXT("Dash hint cleared after returning"), UArenaGameplayAbility_Dash::CanReturnFromDash(Owner.Avatar));
					Shots->Reset();
					WatchProjectiles(Server);
					Press(Local, TEXT("InputTag.Deploy"));
					Next();
					return false;
				}
			case 15:
				{
					const UArenaDeploymentDefinitionData* Drone = ClientShop->Resolve(EArenaTalentSlot::Deployment).Deployment;
					if (!Drone || !RemoteASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Deploy"))))
					{
						return false;
					}
					TActorIterator<AActor> Aircraft(Client, Drone->DeployActor);
					if (!Aircraft)
					{
						return false;
					}
					Local->SetControlRotation((Aircraft->GetActorLocation() - Owner.Avatar->GetPawnViewLocation()).Rotation());
					if (Wait < 1.15)
					{
						return false;
					}
					Test->TestTrue(TEXT("Q spawned a replicated drone on the server"), bool(TActorIterator<AActor>(Server, Drone->DeployActor)));
					CheckCooldown(Client, TAG_LoadoutType_Ability_DeploymentAbility);
					Capture(Client, TEXT("Drone"));
					Press(Local, TEXT("InputTag.Deploy"));
					Next(20);
					return false;
				}
			case 20:
				{
					if (Wait < 2.3)
					{
						return false;
					}
					CheckCooldown(Client, TAG_LoadoutType_Ability_MovementAbility);
					Next();
					return false;
				}
			case 21:
				{
					if (Wait < 4.0)
					{
						return false;
					}
					CheckCooldown(Client, TAG_LoadoutType_Ability_DeploymentAbility);
					const UArenaDeploymentDefinitionData* Drone = ServerShop->Resolve(EArenaTalentSlot::Deployment).Deployment;
					Test->TestEqual(TEXT("Six authoritative payloads despite repeated Q"), Shots->Num(), 6);
					Test->TestFalse(TEXT("Drone despawns after last release"), bool(TActorIterator<AActor>(Server, Drone->DeployActor)));
					Server->RemoveOnActorSpawnedHandler(SpawnHandle);

					// Use a real roof of the production level. Both players can see the horizontal span without standing in its sensor.
					const FVector Above(3000.0, -8200.0, 6500.0);
					FHitResult Ground;
					if (!Test->TestTrue(TEXT("The team arena has a surface below the test lane"),
						Server->LineTraceSingleByObjectType(Ground, Above, Above - FVector::UpVector * 9000.0,
							FCollisionObjectQueryParams(ECC_WorldStatic)) && Ground.ImpactNormal.Z > 0.8f))
					{
						return true;
					}
					Surface = Ground.ImpactPoint;
					Test->AddInfo(FString::Printf(TEXT("Ground for live trap: %s at %s"), *GetNameSafe(Ground.GetActor()), *Surface.ToString()));
					Pawn->SetActorLocation(Surface + FVector(780, 0, 270), false, nullptr, ETeleportType::TeleportPhysics);
					Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
					Pawn->GetCharacterMovement()->StopMovementImmediately();
					Other->SetActorLocation(Surface + FVector(-750, 0, 180), false, nullptr, ETeleportType::TeleportPhysics);
					Other->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
					Other->GetCharacterMovement()->StopMovementImmediately();
					Next();
					return false;
				}
			case 22:
				{
					if (Wait < 0.5 || FVector::Dist(Pawn->GetActorLocation(), Owner.Avatar->GetActorLocation()) > 80.0)
					{
						return false;
					}
					Local->SetControlRotation((Surface - Owner.Avatar->GetPawnViewLocation()).Rotation());
					const FTransform Throw(FRotator(-90, 0, 0), Surface + FVector(0, 0, 180));
					LiveTrap = Cast<AArenaTacticalGrenade>(UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(Server, Throw,
						HostShop->Resolve(EArenaTalentSlot::Secondary).Grenade, Host->GetArenaPlayerState(), Other));
					if (!Test->TestTrue(TEXT("Host spawned the purchased field grenade"), LiveTrap.IsValid()))
					{
						return true;
					}
					Next();
					return false;
				}
			case 23:
				{
					if (Wait < 0.7)
					{
						return false;
					}
					if (!Test->TestTrue(TEXT("Actual floor impact arms the trap on the server"),
						LiveTrap.IsValid() && LiveTrap->IsGrounded() && LiveTrap->GetWireSpan() > 1.0f && !LiveTrap->IsAlarmed()))
					{
						return true;
					}
					UClass* WireClass = LoadClass<AActor>(nullptr, TEXT("/Game/Blueprints/Weapon/Progression/B_TDM_Wire.B_TDM_Wire_C"));
					if (!Test->TestNotNull(TEXT("Tripwire visual"), WireClass))
					{
						return true;
					}
					TActorIterator<AActor> Wire(Client, WireClass);
					if (!Test->TestTrue(TEXT("An enemy sees the host's wire during the fuse"), bool(Wire)))
					{
						return true;
					}
					WireSpan = LiveTrap->GetWireSpan();
					LiveWire = *Wire;
					TActorIterator<AActor> ServerWire(Server, WireClass);
					Test->AddInfo(FString::Printf(TEXT("Tripwire: sensor %.1f cm, server %.1f, client %.1f"), WireSpan,
						ServerWire ? ServerWire->GetActorScale3D().X : 0.0, Wire->GetActorScale3D().X));
					Test->TestTrue(TEXT("Server wire matches its sensor"),
						ServerWire && FMath::IsNearlyEqual(double(WireSpan), ServerWire->GetActorScale3D().X, 1.0));
					Test->TestTrue(TEXT("Client indicator agrees with the authoritative tripwire length"),
						FMath::IsNearlyEqual(double(WireSpan), Wire->GetActorScale3D().X, 1.0));
					Capture(Client, TEXT("Wire"));
					Next();
					return false;
				}
			case 24:
				{
					TActorIterator<AArenaGroundAreaEffect> Area(Client);
					if (LiveTrap.IsValid() || !Area || Area->GetVisualCells().IsEmpty())
					{
						return false;
					}
					Test->TestFalse(TEXT("Detonation removes the replicated wire"), LiveWire.IsValid());
					const FArenaGroundAreaSettings& Settings = Area->GetSettings();
					Test->TestTrue(TEXT("Fire follows the actual wire span on the opposing client"),
						Settings.StripHalfWidth > 0.0f && FMath::IsNearlyEqual(Settings.Radius * 2.0f, WireSpan, 1.0f));
					Next();
					return false;
				}
			case 25:
				{
					if (Wait < 1.25)
					{
						return false;
					}
					Capture(Client, TEXT("FireStrip"));
					Next();
					return false;
				}
			case 26:
				{
					if (TActorIterator<AArenaGroundAreaEffect>(Server) || TActorIterator<AArenaGroundAreaEffect>(Client))
					{
						return false;
					}
					Other->SetActorLocation(Surface + FVector(0, 0, 180), false, nullptr, ETeleportType::TeleportPhysics);
					Press(Host, TEXT("InputTag.Deploy"));
					Next();
					return false;
				}
			case 27:
				{
					const UArenaDeploymentDefinitionData* Shield = HostShop->Resolve(EArenaTalentSlot::Deployment).Deployment;
					TActorIterator<AActor> Dome(Client, Shield->DeployActor);
					if (!Dome)
					{
						return false;
					}
					Local->SetControlRotation((Dome->GetActorLocation() - Owner.Avatar->GetPawnViewLocation()).Rotation());
					if (Wait < 0.9)
					{
						return false;
					}
					Test->TestTrue(TEXT("Host's shield is visible to an enemy and Q is on cooldown"),
						HostASC->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Deploy"))));
					Capture(Client, TEXT("Shield"));
					Shots->Reset();
					WatchProjectiles(Server);
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
			case 28:
				{
					// Allow time for the last independently aimed shot to traverse the gap.
					if (Shots->Num() < 3 || Wait < 1.9 || IsVolleyInFlight())
					{
						return false;
					}
					Server->RemoveOnActorSpawnedHandler(SpawnHandle);
					const UArenaDeploymentDefinitionData* Shield = HostShop->Resolve(EArenaTalentSlot::Deployment).Deployment;
					TActorIterator<AActor> Dome(Server, Shield->DeployActor);
					if (!Test->TestTrue(TEXT("Shield is still deployed"), bool(Dome)))
					{
						return true;
					}
					Test->TestEqual(TEXT("Exactly three shots against the active shield"), Shots->Num(), 3);
					for (const TWeakObjectPtr<AArenaGrenadeBase>& Shot : *Shots)
					{
						const auto* Blade = Cast<AArenaReturningShuriken>(Shot.Get());
						if (Test->TestTrue(TEXT("Shield lodges each blade in a real burst"), Blade && Blade->IsStuck()))
						{
							const double Distance = FVector::Dist(Blade->GetActorLocation(), Dome->GetActorLocation());
							Test->AddInfo(FString::Printf(TEXT("Shield contact: %.1f cm from center"), Distance));
							Test->TestTrue(TEXT("Blade stops on the shield surface"), FMath::IsNearlyEqual(Distance, double(Shield->BarrierRadius), 24.0));
						}
					}
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
			case 29:
				{
					const UArenaDeploymentDefinitionData* Shield = HostShop->Resolve(EArenaTalentSlot::Deployment).Deployment;
					if (TActorIterator<AActor>(Client, Shield->DeployActor) || TActorIterator<AActor>(Server, Shield->DeployActor))
					{
						return false;
					}
					for (const TWeakObjectPtr<AArenaGrenadeBase>& Shot : *Shots)
					{
						Test->TestFalse(TEXT("No blades left after manual recall and shield expiry"), Shot.IsValid());
					}
					Eliminate(RemoteASC, HostASC);
					Next();
					return false;
				}
			default:
				return true;
			}
		}

		// A real 20-point team match leaves enough scoring room for the entire tree without changing awards.
		bool CheckFullKit(AArenaPlayerController* Host, AArenaPlayerController* Remote, AArenaPlayerController* Local, double Wait)
		{
			UWorld* Client = Local->GetWorld();
			auto* ServerShop = Remote->GetArenaPlayerState()->GetProgression();
			auto* ClientShop = Local->GetArenaPlayerState()->GetProgression();
			const FArenaProgressionSnapshot& Owner = ClientShop->GetSnapshot();
			const FArenaProgressionSnapshot& Authority = ServerShop->GetSnapshot();
			AArenaCharacter* Pawn = Authority.Avatar;
			const auto* OwnerPrimary = UArenaShurikenItemInstance::Find(Owner.Avatar);
			const auto* ServerPrimary = UArenaShurikenItemInstance::Find(Pawn);
			if (!OwnerPrimary || !ServerPrimary)
			{
				return false;
			}
			switch (Stage)
			{
			case 2:
				{
					UArenaTalentScreen* Screen = Active<UArenaTalentScreen>(Client);
					if (Wait < 0.5 || !Screen || Active<UArenaConfirmationScreen>(Client) || Owner.Owned.Num() != RequestIndex)
					{
						return false;
					}
					if (!Test->TestTrue(TEXT("Both peers agree after each confirmed purchase"), Authority.Owned == Owner.Owned &&
						Authority.Balance == Owner.Balance && Owner.Balance == 35 - Spent && ServerShop->CanShop() && ClientShop->CanShop()))
					{
						return true;
					}
					if (RequestIndex == FullBuild.Num())
					{
						Test->TestTrue(TEXT("Twelve purchases consumed exactly 35 points"), Owner.Owned == FullBuild && Owner.Balance == 0);
						Capture(Client, TEXT("FullKit"));
						Press(Local, TEXT("InputTag.OpenLoadoutMenu"));
						Pawn->SetActorLocation(Pawn->GetActorLocation() + FVector(0, 0, 7500), false, nullptr, ETeleportType::TeleportPhysics);
						Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
						Pawn->GetCharacterMovement()->StopMovementImmediately();
						Local->SetControlRotation(FRotator::ZeroRotator);
						Next(4);
						return false;
					}

					if (RequestIndex == 0)
					{
						Capture(Client, TEXT("Earned35"));
					}
					const FName Id = FullBuild[RequestIndex];
					if (!Click(Screen->GetWidgetFromName(FName(*(TEXT("Node_") + Id.ToString())))))
					{
						return true;
					}
					Next();
					return false;
				}
			case 3:
				{
					UArenaConfirmationScreen* Dialog = Active<UArenaConfirmationScreen>(Client);
					if (Wait < 0.4 || !Dialog)
					{
						return false;
					}
					const FArenaTalentNode* Node = ClientShop->GetDefinition()->FindNode(FullBuild[RequestIndex]);
					UDynamicEntryBox* Buttons = Cast<UDynamicEntryBox>(Dialog->GetWidgetFromName(TEXT("EntryBox_Buttons")));
					if (!Test->TestTrue(TEXT("Node and confirmation are available"), Node && Buttons && Buttons->GetAllEntries().Num() == 2) ||
						!Click(Buttons->GetAllEntries()[0]))
					{
						return true;
					}
					Spent += Node->Cost;
					++RequestIndex;
					Next(2);
					return false;
				}
			case 4:
				{
					if (Wait < 0.6 || ClientShop->CanShop() || Active<UArenaTalentScreen>(Client))
					{
						return false;
					}
					WatchProjectiles(Host->GetWorld());
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
			case 5:
				{
					if (Shots->Num() < 4 || !OwnerPrimary->GetActiveShuriken() || IsVolleyInFlight())
					{
						return false;
					}
					Host->GetWorld()->RemoveOnActorSpawnedHandler(SpawnHandle);
					if (!Test->TestEqual(TEXT("Exactly four blades in the fan"), Shots->Num(), 4))
					{
						return true;
					}
					TArray<double> Yaws;
					for (int32 Index = 0; Index < Shots->Num(); ++Index)
					{
						const auto* Blade = Cast<AArenaReturningShuriken>((*Shots)[Index].Get());
						if (!Test->TestNotNull(TEXT("Each blade survives the outbound flight"), Blade))
						{
							return true;
						}
						const double Travel = FVector::Dist((*Origins)[Index], Blade->GetActorLocation());
						Test->AddInfo(FString::Printf(TEXT("Fan blade %d: %.2f s after input, %.2f s on server, %.1f cm from launch"),
							Index, Wait, Blade->GetGameTimeSinceCreation(), Travel));
						Test->TestTrue(TEXT("Fan keeps manual recall on every blade"), Blade->IsStuck());
						// Chord length is slightly shorter than the 25 m path under gravity.
						Test->TestTrue(TEXT("Every fan blade reaches the configured limit"), FMath::IsNearlyEqual(Travel, 2500.0, 15.0));
						Yaws.Add(Blade->GetActorRotation().Yaw);
					}
					Yaws.Sort();
					Test->AddInfo(FString::Printf(TEXT("Four-way fan yaw %.2f, %.2f, %.2f, %.2f"), Yaws[0], Yaws[1], Yaws[2], Yaws[3]));
					for (int32 Index = 1; Index < Yaws.Num(); ++Index)
					{
						Test->TestTrue(TEXT("Even ten-degree spacing over thirty degrees"), FMath::IsNearlyEqual(Yaws[Index] - Yaws[Index - 1], 10.0, 0.15));
					}
					Press(Local, TEXT("InputTag.Grenade.Primary"));
					Next();
					return false;
				}
			case 6:
				{
					if (OwnerPrimary->GetCommand().Action != EArenaBladeAction::Bonus || ServerPrimary->GetCommand().Action != EArenaBladeAction::Bonus || OwnerPrimary->GetActiveShuriken() || ServerPrimary->GetActiveShuriken())
					{
						return false;
					}
					OldPawn = Pawn;
					Eliminate(Host->GetArenaAbilitySystemComponent(), Remote->GetArenaAbilitySystemComponent());
					Next();
					return false;
				}
			case 7:
				{
					if (OldPawn.Get() == Pawn || !ClientShop->CanShop() || Owner.Balance != 1 || Wait < 0.7)
					{
						return false;
					}
					Test->TestTrue(TEXT("Full kit persists on the next life with only the new death point"),
						Authority.Owned == FullBuild && Owner.Owned == FullBuild && Authority.Balance == 1 && ServerShop->CanShop());
					Test->TestFalse(TEXT("Catch bonus does not cross a death"), OwnerPrimary->GetCommand().Action == EArenaBladeAction::Bonus || ServerPrimary->GetCommand().Action == EArenaBladeAction::Bonus);
					for (FName Input : {FName(TEXT("InputTag.OpenLoadoutMenu")), FName(TEXT("InputTag.Grenade.Primary")), FName(TEXT("InputTag.Grenade.Special")),
						FName(TEXT("InputTag.Mobility")), FName(TEXT("InputTag.Deploy"))})
					{
						Test->TestEqual(TEXT("One server grant per input after fourteen deaths"), CountInputs(Remote->GetArenaAbilitySystemComponent(), Input), 1);
						Test->TestEqual(TEXT("One client grant per input after fourteen deaths"), CountInputs(Local->GetArenaAbilitySystemComponent(), Input), 1);
					}
					Capture(Client, TEXT("RestoredFullKit"));
					return true;
				}
			default:
				Test->AddError(TEXT("Unexpected full kit stage"));
				return true;
			}
		}

		void Next(int32 NextStage = INDEX_NONE)
		{
			Test->AddInfo(FString::Printf(TEXT("Completed TDM stage %d. %s"), Stage, *Status));
			Stage = NextStage == INDEX_NONE ? Stage + 1 : NextStage;
			Since = GetCurrentRunTime();
		}

		void Evacuate(AArenaCharacter* Pawn) const
		{
			Pawn->SetActorLocation(Pawn->GetActorLocation() + FVector(0, 0, 4500), false, nullptr, ETeleportType::TeleportPhysics);
			Pawn->GetCharacterMovement()->StopMovementImmediately();
		}

		static void PressKey(const FKey& Key)
		{
			const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
			FSlateApplication::Get().ProcessKeyDownEvent(Event);
			FSlateApplication::Get().ProcessKeyUpEvent(Event);
		}

		bool NavigateTo(UArenaTalentScreen* Screen, const UArenaProgressionDefinition* Definition, FName Id, const FKey& MobilityKey = EKeys::LeftShift) const
		{
			UWidget* Button = Screen->GetWidgetFromName(FName(*(TEXT("Node_") + Id.ToString())));
			const auto* Detail = Cast<UTextBlock>(Screen->GetWidgetFromName(TEXT("DetailText")));
			const FArenaTalentNode* Node = Definition->FindNode(Id);
			if (!Test->TestTrue(TEXT("Navigation target exists"), Button && Button->GetCachedWidget() && Detail && Node))
			{
				return false;
			}
			FSlateApplication::Get().SetKeyboardFocus(Button->GetCachedWidget(), EFocusCause::Navigation);
			const FText Expected = Node->Slot == EArenaTalentSlot::Mobility ?
				FText::FormatNamed(Node->Description, TEXT("Key"), MobilityKey.GetDisplayName(false)) : Node->Description;
			return Test->TestTrue(FString::Printf(TEXT("Keyboard focus previews %s without buying"), *Id.ToString()),
				(Button->HasAnyUserFocus() || Button->HasFocusedDescendants()) && Detail->GetText().EqualTo(Expected));
		}

		bool CheckTreeViewports(UArenaTalentScreen* Screen, const UArenaProgressionDefinition* Definition)
		{
			// Check the real rendered client, including its DPI scale and any window chrome.
			const FVector2D Sizes[] = {{1280, 720}, {2520, 1080}, {1920, 1080}};
			const TCHAR* Names[] = {TEXT("Tree720"), TEXT("TreeWide"), TEXT("Tree")};
			if (GetCurrentRunTime() < NextLayoutCheck)
			{
				return false;
			}
			UWorld* World = Screen->GetWorld();
			UGameViewportClient* Client = World->GetGameViewport();
			const TSharedPtr<SWindow> Window = Client->GetWindow();
			const TSharedPtr<SViewport> Viewport = Client->GetGameViewportWidget();
			if (!Test->TestTrue(TEXT("Rendered tree requires a real client viewport"), Window && Viewport))
			{
				return true;
			}
			const FGeometry& Geometry = Viewport->GetCachedGeometry();
			const FVector2D Current = Geometry.LocalToAbsolute(Geometry.GetLocalSize()) - Geometry.LocalToAbsolute(FVector2D::ZeroVector);
			const FVector2D Desired = Sizes[LayoutIndex];
			if (!Current.Equals(Desired, 1.5) && ResizeAttempts < 3)
			{
				// Measure the actual viewport, since the OS and PIE can add different border sizes.
				RequestedWindow += Desired - Current;
				Window->Resize(RequestedWindow);
				++ResizeAttempts;
				NextLayoutCheck = GetCurrentRunTime() + 0.45;
				return false;
			}

			Test->TestTrue(FString::Printf(TEXT("Client viewport %s (actual %s)"), *Desired.ToString(), *Current.ToString()),
				Current.Equals(Desired, 1.5));
			for (const FArenaTalentNode& Node : Definition->Nodes)
			{
				const UWidget* Button = Screen->GetWidgetFromName(FName(*(TEXT("Node_") + Node.Id.ToString())));
				if (!Test->TestTrue(TEXT("Rendered node has a Slate widget"), Button && Button->GetCachedWidget()))
				{
					return true;
				}
				const FGeometry& ButtonGeometry = Button->GetCachedGeometry();
				const FVector2D Center = ButtonGeometry.LocalToAbsolute(ButtonGeometry.GetLocalSize() * 0.5f);
				const FWidgetPath Path = FSlateApplication::Get().LocateWindowUnderMouse(Center, {Window.ToSharedRef()}, false);
				Test->TestTrue(FString::Printf(TEXT("Hit grid identifies %s at %s"), *Node.Id.ToString(), *Current.ToString()),
					Path.IsValid() && Path.ContainsWidget(Button->GetCachedWidget().Get()));
			}
			Capture(World, Names[LayoutIndex]);
			Test->AddInfo(FString::Printf(TEXT("Checked %d node centers in viewport %s"), Definition->Nodes.Num(), *Current.ToString()));
			ResizeAttempts = 0;
			++LayoutIndex;
			return LayoutIndex == UE_ARRAY_COUNT(Sizes);
		}

		bool Click(UWidget* Widget) const
		{
			UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget);
			if (!Test->TestNotNull(TEXT("CommonUI button"), Button))
			{
				return false;
			}
			if (!bCapture)
			{
				Button->ProcessEvent(Button->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
				return true;
			}

			UGameViewportClient* Viewport = Button->GetWorld()->GetGameViewport();
			TSharedPtr<SWindow> Window = Viewport->GetWindow();
			if (!Window)
			{
				Test->AddError(TEXT("Missing viewport window"));
				return false;
			}
			const FGeometry& Geometry = Button->GetCachedGeometry();
			const FVector2D Point = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5f);
			FSlateApplication& App = FSlateApplication::Get();
			const FWidgetPath Path = App.LocateWindowUnderMouse(Point, {Window.ToSharedRef()}, false);
			if (!Test->TestTrue(TEXT("Rendered button participates in the hit grid"), Path.IsValid()))
			{
				return false;
			}
			const TSet<FKey> None;
			const TSet<FKey> Held = {EKeys::LeftMouseButton};
			const FPointerEvent Move(0, Point, Point - FVector2D(2, 0), None, EKeys::Invalid, 0.0f, FModifierKeysState());
			const FPointerEvent Down(0, Point, Point, Held, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
			const FPointerEvent Up(0, Point, Point, None, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
			App.RoutePointerMoveEvent(Path, Move, false);
			const bool bDown = App.RoutePointerDownEvent(Path, Down).IsEventHandled();
			const bool bUp = App.RoutePointerUpEvent(Path, Up).IsEventHandled();
			Test->AddInfo(FString::Printf(TEXT("Routed %s click at %s on %s (down %d, up %d)"), *Widget->GetName(),
				*Point.ToString(), *Path.GetLastWidget()->GetTypeAsString(), bDown, bUp));
			return true;
		}

		void CheckCooldown(UWorld* World, FGameplayTag Slot, bool bExpectLocked = false) const
		{
			if (!bCapture)
			{
				return;
			}
			bool bFound = false;
			for (TObjectIterator<UUserWidget> It; It; ++It)
			{
				UClass* WidgetClass = It->GetClass();
				if (It->GetWorld() != World || WidgetClass->GetFName() != TEXT("W_GrenadeCooldownSlot_C") || !It->GetCachedWidget().IsValid())
				{
					continue;
				}
				const FStructProperty* Tag = FindFProperty<FStructProperty>(WidgetClass, TEXT("SlotTag"));
				if (Tag && *Tag->ContainerPtrToValuePtr<FGameplayTag>(*It) == Slot)
				{
					const FBoolProperty* Charging = FindFProperty<FBoolProperty>(WidgetClass, TEXT("Charging"));
					const FNumericProperty* Duration = FindFProperty<FNumericProperty>(WidgetClass, TEXT("Duration"));
					const UTextBlock* Label = Cast<UTextBlock>(It->GetWidgetFromName(TEXT("CooldownTime")));
					const auto* Image = Cast<UImage>(It->GetWidgetFromName(TEXT("WeaponCard")));
					auto* Material = Image ? Cast<UMaterialInstanceDynamic>(Image->GetBrush().GetResourceObject()) : nullptr;
					if (!Charging || !Duration || !Label || !Material)
					{
						continue;
					}

					const float Progress = Material->K2_GetScalarParameterValue(TEXT("Animate_CoolDown"));
					const double Seconds = Duration->GetFloatingPointPropertyValue(Duration->ContainerPtrToValuePtr<void>(*It));
					const double Remaining = Seconds * (1.0 - Progress);
					const bool bLocked = Material->K2_GetScalarParameterValue(TEXT("Glyph")) < -0.5f;
					const bool bShowTime = !bExpectLocked && Remaining > 0.0 && Remaining <= 3.0;
					const bool bReadoutVisible = Material->K2_GetScalarParameterValue(TEXT("ReadoutVisible")) > 0.5f;
					const bool bCharging = Charging->GetPropertyValue_InContainer(*It);
					Test->AddInfo(FString::Printf(TEXT("HUD slot %s, charging %d, locked %d, progress %.3f, remaining %.3f, visible %d"),
						*Slot.ToString(), bCharging, bLocked, Progress, Remaining, Label->IsVisible()));
					bFound |= bCharging && bLocked == bExpectLocked && Progress > 0.0f && Progress < 1.0f && Seconds > 0.0 &&
						bReadoutVisible == bShowTime && Label->IsVisible() == bShowTime && (!bShowTime || !Label->GetText().IsEmpty());
				}
			}
			Test->TestTrue(FString::Printf(TEXT("Cooldown advances and only equipped slots count down the final three seconds for %s"), *Slot.ToString()), bFound);
		}

		void Capture(UWorld* World, const FString& Name) const
		{
			if (!bCapture)
			{
				return;
			}
			UGameViewportClient* Client = World ? World->GetGameViewport() : nullptr;
			const TSharedPtr<SViewport> Viewport = Client ? Client->GetGameViewportWidget() : nullptr;
			TArray<FColor> Pixels;
			FIntVector Size = FIntVector::ZeroValue;
			if (!Viewport || !FSlateApplication::Get().TakeScreenshot(Viewport.ToSharedRef(), Pixels, Size))
			{
				Test->AddError(TEXT("Failed to capture the real client viewport"));
				return;
			}
			for (FColor& Pixel : Pixels)
			{
				Pixel.A = 255;
			}
			TArray64<uint8> Data;
			FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, Data);
			const FString File = FPaths::ProjectSavedDir() / TEXT("Automation/Progression") / ((bDedicated ? TEXT("Dedicated") : TEXT("")) + Name + TEXT(".png"));
			Test->TestTrue(TEXT("Saved client screenshot"), FFileHelper::SaveArrayToFile(Data, *File));
			Test->AddInfo(FString::Printf(TEXT("Captured %s (%d x %d)"), *File, Size.X, Size.Y));
		}

		FAutomationTestBase* Test;
		const bool bUpgrades;
		const EMatchScenario MatchScenario;
		TWeakObjectPtr<AArenaGrenadeBase> PortalShot;
		TWeakObjectPtr<AActor> PortalExit;
		TWeakObjectPtr<AArenaTacticalGrenade> LateGrenade;
		TWeakObjectPtr<UEnhancedInputUserSettings> MenuSettings;
		TArray<FMapPlayerKeyArgs> OriginalBindings;
		const bool bDelayedPassive;
		const bool bCommands;
		const bool bDedicated;
		const bool bFullKit;
		FGameplayAbilitySpecHandle DelayedStart;
		FGameplayAbilitySpecHandle DelayedCancel;
		FGameplayAbilitySpecHandle DelayedEnd;
		FGameplayAbilitySpecHandle ImmediateStart;
		FGameplayAbilitySpecHandle LaterStart;
		double FirstDeltaTime = 0.0;
		TWeakObjectPtr<APawn> CardPawn;
		TWeakObjectPtr<APawn> CardOwner;
		TWeakObjectPtr<UArenaInventoryItemInstance> OriginalPrimary;
		TWeakObjectPtr<UArenaInventoryItemInstance> OriginalSecondary;
		FActiveGameplayEffectHandle CardCooldown;
		TSubclassOf<UArenaInventoryItemDefinition> MovementClass;
		TSubclassOf<UArenaInventoryItemDefinition> DeploymentClass;
		TSubclassOf<AActor> ShieldClass;
		TWeakObjectPtr<UArenaInventoryItemInstance> OriginalMovement;
		TWeakObjectPtr<UArenaInventoryItemInstance> OriginalDeployment;
		TArray<FActiveGameplayEffectHandle> DashEffects;
		TArray<FActiveGameplayEffectHandle> DeployEffects;
		FString LastAttachments;
		double CheckingAttachmentsSince = -1.0;
		int32 Trades = 0;
		int32 Losses = 0;
		int32 Spent = 0;
		int32 RequestIndex = 0;
		const TArray<FName> FullBuild = {
			TEXT("Recall1"), TEXT("Recall2"), TEXT("Recall3"), TEXT("Fan"),
			TEXT("Trap1"), TEXT("Trap2"), TEXT("Trap3"), TEXT("Split"),
			TEXT("Roll"), TEXT("Kick"), TEXT("Drone"), TEXT("Turn")
		};
		const TArray<FName> RemoteBuild = {
			TEXT("Recall1"), TEXT("Recall2"), TEXT("Recall3"), TEXT("Burst"), TEXT("Dash"), TEXT("Return"), TEXT("Drone"),
			TEXT("Air1"), TEXT("Air2"), TEXT("Air3")
		};
		const TArray<FName> HostBuild = {
			TEXT("Bounce1"), TEXT("Bounce2"), TEXT("Bounce3"), TEXT("Fan"), TEXT("Roll"), TEXT("Shield"),
			TEXT("Trap1"), TEXT("Trap2"), TEXT("Trap3"), TEXT("Fire")
		};
		int32 Stage = 0;
		double Since = 0.0;
		double NextReport = 0.0;
		bool bServerReturned = false;
		bool bRequestedRematch = false;
		bool bCheckedHighlights = false;
		bool bCancelledOnce = false;
		bool bMenuKeyDown = false;
		TWeakObjectPtr<UArenaProgressionComponent> ObservedShop;
		TWeakObjectPtr<const UTextBlock> CueLabel;
		FDelegateHandle PurchaseHook;
		TOptional<EArenaPurchaseResult> BounceResult;
		bool bPreparedWindow = false;
		int32 LayoutIndex = 0;
		int32 ResizeAttempts = 0;
		double NextLayoutCheck = 0.0;
		FVector2D RequestedWindow = FVector2D(1920, 1080);
		bool bCapture = FParse::Param(FCommandLine::Get(), TEXT("ArenaTalentScreens"));
		FString Status;
		TWeakObjectPtr<UWorld> PreviousServer;
		TWeakObjectPtr<AArenaCharacter> OldPawn;
		TWeakObjectPtr<AArenaCharacter> OldHost;
		TWeakObjectPtr<AArenaTacticalGrenade> LiveTrap;
		TWeakObjectPtr<AActor> LiveWire;
		float WireSpan = 0.0f;
		FVector Surface = FVector::ZeroVector;
		FVector RoomPoint = FVector::ZeroVector;
		FVector RollStart = FVector::ZeroVector;
		double FuseStart = 0;
		FDelegateHandle SpawnHandle;
		TSharedRef<TArray<TWeakObjectPtr<AArenaGrenadeBase>>> Shots = MakeShared<TArray<TWeakObjectPtr<AArenaGrenadeBase>>>();
		TSharedRef<TArray<FVector>> Origins = MakeShared<TArray<FVector>>();
	};
}

static bool StartProgressionMatch(FAutomationTestBase* Test, ArenaProgressionNetwork::EMatchScenario Scenario)
{
	using namespace ArenaProgressionNetwork;
	const bool bThreePlayers = Scenario == EMatchScenario::Attribution || Scenario == EMatchScenario::FullKit;
	if (GEditor->PlayWorld)
	{
		Test->AddError(TEXT("Run the match test without a running PIE session"));
		return false;
	}
	TSharedRef<FFixture> Fixture = MakeShared<FFixture>(Scenario == EMatchScenario::FullKit);
	Fixture->Seamless->SetWithCurrentPriority(1);
	FNetDriverDefinition Driver;
	Driver.DefName = NAME_GameNetDriver;
	Driver.DriverClassName = TEXT("/Script/OnlineSubsystemUtils.IpNetDriver");
	Driver.DriverClassNameFallback = Driver.DriverClassName;
	GEngine->NetDriverDefinitions.RemoveAll([](const FNetDriverDefinition& Item)
	{
		return Item.DefName == NAME_GameNetDriver;
	});
	GEngine->NetDriverDefinitions.Add(Driver);
	FAutomationEditorCommonUtils::LoadMap(TEXT("/Game/Maps/PVP_Resize_and_Design"));
	ULevelEditorPlaySettings* Settings = NewObject<ULevelEditorPlaySettings>();
	Settings->SetPlayNetMode(Scenario == EMatchScenario::DedicatedCommands ? PIE_Client : PIE_ListenServer);
	Settings->SetPlayNumberOfClients(bThreePlayers ? 3 : 2);
	Settings->SetRunUnderOneProcess(true);
	int32 Port = Scenario == EMatchScenario::Cards ? 17959 : 17958;
	FParse::Value(FCommandLine::Get(), TEXT("ArenaTestPort="), Port);
	Settings->SetServerPort(Port);
	const bool bCapture = !bThreePlayers && FParse::Param(FCommandLine::Get(), TEXT("ArenaTalentScreens"));
	const FIntPoint Size = bCapture ? FIntPoint(1920, 1080) : FIntPoint(960, 540);
	Settings->SetClientWindowSize(Size);
	if (bCapture)
	{
		// PIE uses a separate, previously saved window size for the primary player.
		Settings->NewWindowWidth = Size.X;
		Settings->NewWindowHeight = Size.Y;
	}
	FRequestPlaySessionParams Request;
	Request.EditorPlaySettings = Settings;
	Request.bAllowOnlineSubsystem = false;
	GEditor->RequestPlaySession(Request);
	if (Scenario == EMatchScenario::Attribution)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FCheckAttribution(Test));
	}
	else
	{
		ADD_LATENT_AUTOMATION_COMMAND(FCheckMatch(Test, Scenario));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fixture]()
	{
		return Fixture->Finished();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionNetworkTest, "Arena.Progression.Network.RoomPurchaseAndRespawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaProgressionNetworkTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::Room);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaTalentMenuBindingTest, "Arena.Progression.Network.RemappedTalentMenu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaTalentMenuBindingTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::MenuBinding);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGrenadePortalTest, "Arena.Grenade.Portal.Network.Match",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaGrenadePortalTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::GrenadePortal);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLateTacticalGrenadeTest, "Arena.Grenade.Tactical.LateRelevance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaLateTacticalGrenadeTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::LateGrenade);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGrenadeCardLifecycleTest, "Arena.Grenade.Cooldown.InventoryCardLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaGrenadeCardLifecycleTest::RunTest(const FString& Parameters)
{
	TArray<FName> Dependencies;
	TestTrue(TEXT("The cooldown widget is indexed"), IAssetRegistry::GetChecked().GetDependencies(
		TEXT("/Game/UI/Hud/GrenadeBar/W_GrenadeCooldownSlot"), Dependencies));
	TestFalse(TEXT("The HUD uses the skill atlas without any retired button assets"), Dependencies.ContainsByPredicate([](FName Package)
	{
		return Package.ToString().StartsWith(TEXT("/Game/UI/HQUI_Buttons_V2/"));
	}));
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::Cards);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaDelayedPassiveTest, "Arena.Progression.Network.DelayedPassive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaDelayedPassiveTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::DelayedPassive);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaInventoryCommandsTest, "Arena.Progression.Network.InventoryCommands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaInventoryCommandsTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::InventoryCommands);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaDedicatedInventoryCommandsTest, "Arena.Progression.Network.DedicatedInventoryCommands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaDedicatedInventoryCommandsTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::DedicatedCommands);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionUpgradesTest, "Arena.Progression.Network.PurchasedCombat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaProgressionUpgradesTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::Upgrades);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionAttributionTest, "Arena.Progression.Network.ThreePlayerAttribution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaProgressionAttributionTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::Attribution);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProgressionFullMatchTest, "Arena.Progression.Network.FullKitByPurchase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaProgressionFullMatchTest::RunTest(const FString& Parameters)
{
	return StartProgressionMatch(this, ArenaProgressionNetwork::EMatchScenario::FullKit);
}
#endif
