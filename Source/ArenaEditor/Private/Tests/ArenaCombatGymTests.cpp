// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "AIController.h"
#include "Actor/ArenaGroundAreaEffect.h"
#include "Actor/ArenaGymPatrolPoint.h"
#include "Actor/ArenaGymStation.h"
#include "ArenaGameplayTags.h"
#include "ArenaLogChannels.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "Components/BoxComponent.h"
#include "Components/Image.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/TargetPoint.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameMode/ArenaCombatGymMode.h"
#include "GameplayEffect.h"
#include "ImageUtils.h"
#include "InputKeyEventArgs.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Inventory/InventoryFragment_QuickBarIcon.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Navigation/PathFollowingComponent.h"
#include "PlayInEditorDataTypes.h"
#include "Player/ArenaGymBotController.h"
#include "Player/ArenaPlayerController.h"
#include "Player/ArenaPlayerState.h"
#include "Player/ArenaProgressionComponent.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "System/ArenaSystemStatics.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/ArenaConfirmationScreen.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/ArenaUIColorLibrary.h"
#include "UI/IndicatorSystem/ArenaIndicatorManagerComponent.h"
#include "UI/IndicatorSystem/IndicatorDescriptor.h"
#include "UI/Widget/ArenaTalentScreen.h"
#include "UI/Widget/ArenaTargetPlate.h"
#include "UnrealClient.h"
#include "Weapon/ArenaDeploymentBehaviorComponent.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Weapon/ArenaReturningShuriken.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"

namespace ArenaCombatGymTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	constexpr const TCHAR* Map = TEXT("/Game/Maps/CombatGym");

	template <typename T>
	T* Find(UWorld* World, FName Tag)
	{
		for (T* Actor : TActorRange<T>(World))
		{
			if (Actor->ActorHasTag(Tag))
			{
				return Actor;
			}
		}
		return nullptr;
	}

	void CheckSkillIcons(FAutomationTestBase& Test, UWorld* World, const UArenaProgressionComponent* Progression)
	{
		for (EArenaTalentSlot Slot : {EArenaTalentSlot::Mobility, EArenaTalentSlot::Deployment})
		{
			const FGameplayTag Input = Slot == EArenaTalentSlot::Mobility ?
				FGameplayTag(TAG_LoadoutType_Ability_MovementAbility) : FGameplayTag(TAG_LoadoutType_Ability_DeploymentAbility);
			const auto Build = Progression->Resolve(Slot);
			const auto* Item = Build.Item ? GetDefault<UArenaInventoryItemDefinition>(Build.Item) : nullptr;
			const auto* Icon = Item ? Cast<UInventoryFragment_QuickBarIcon>(Item->FindFragmentByClass(UInventoryFragment_QuickBarIcon::StaticClass())) : nullptr;
			const UObject* Expected = Icon ? Icon->Brush.GetResourceObject() : nullptr;
			bool bMatched = false;
			for (TObjectIterator<UUserWidget> It; It; ++It)
			{
				if (It->GetWorld() != World || It->GetClass()->GetFName() != TEXT("W_GrenadeCooldownSlot_C") || !It->GetCachedWidget().IsValid())
				{
					continue;
				}
				const FStructProperty* Tag = FindFProperty<FStructProperty>(It->GetClass(), TEXT("SlotTag"));
				if (Tag && *Tag->ContainerPtrToValuePtr<FGameplayTag>(*It) == Input)
				{
					const auto* Card = Cast<UImage>(It->GetWidgetFromName(TEXT("WeaponCard")));
					auto* Material = Card ? Cast<UMaterialInstanceDynamic>(Card->GetBrush().GetResourceObject()) : nullptr;
					const UTexture* Texture = Material ? Material->K2_GetTextureParameterValue(TEXT("IconTexture")) : nullptr;
					Test.AddInfo(FString::Printf(TEXT("HUD %s shows %s for %s"), *Input.ToString(), *GetNameSafe(Texture), *GetNameSafe(Build.Item.Get())));
					if (Material)
					{
						const float Glyph = Material->K2_GetScalarParameterValue(TEXT("Glyph"));
						bMatched |= Build.Item ? Glyph >= 0.0f && Texture && Texture == Expected : Glyph < -0.5f;
					}
				}
			}
			Test.TestTrue(FString::Printf(TEXT("HUD reflects the current inventory on %s"), *Input.ToString()), bMatched);
		}
	}

	int32 CountInputs(AArenaPlayerController* Controller, FName Input)
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Input);
		int32 Count = 0;
		for (const FGameplayAbilitySpec& Spec : Controller->GetArenaAbilitySystemComponent()->GetActivatableAbilities())
		{
			if (!Spec.PendingRemove && Spec.GetDynamicSpecSourceTags().HasTagExact(Tag))
			{
				++Count;
			}
		}
		return Count;
	}

	UArenaTalentScreen* Menu(UWorld* World)
	{
		for (TObjectIterator<UArenaTalentScreen> It; It; ++It)
		{
			if (It->GetWorld() == World && It->IsActivated())
			{
				return *It;
			}
		}
		return nullptr;
	}

	bool HasConfirmation(UWorld* World)
	{
		for (TObjectIterator<UArenaConfirmationScreen> It; It; ++It)
		{
			if (It->GetWorld() == World && It->IsActivated())
			{
				return true;
			}
		}
		return false;
	}

	enum class EDrill : uint8
	{
		Training,
		ExternalUpgrade,
		Cover,
		TargetPlate
	};

	UArenaTargetPlate* FindPlate(AArenaPlayerController* Viewer, const FString& Name, AArenaCharacter** OutTarget = nullptr)
	{
		const auto* Manager = UArenaIndicatorManagerComponent::GetComponent(Viewer);
		if (Manager)
		{
			for (UIndicatorDescriptor* Indicator : Manager->GetIndicators())
			{
				auto* Pawn = Cast<AArenaCharacter>(Indicator->GetDataObject());
				const auto* State = Pawn ? Pawn->GetPlayerState<AArenaPlayerState>() : nullptr;
				if (State && State->GetPlayerName() == Name)
				{
					if (OutTarget)
					{
						*OutTarget = Pawn;
					}
					return Cast<UArenaTargetPlate>(Indicator->GetWidget());
				}
			}
		}
		return nullptr;
	}

	FString PlateText(UArenaTargetPlate* Plate, FName Field)
	{
		const auto* Text = Plate ? Cast<UTextBlock>(Plate->GetWidgetFromName(Field)) : nullptr;
		return Text ? Text->GetText().ToString() : TEXT("<missing>");
	}

	bool CheckReading(UArenaTargetPlate* Plate, int32 Remaining, int32 Max = 100, int32 Team = 1)
	{
		const UImage* Rail = Plate ? Cast<UImage>(Plate->GetWidgetFromName(TEXT("HealthRail"))) : nullptr;
		auto* Material = Rail ? Cast<UMaterialInstanceDynamic>(Rail->GetBrush().GetResourceObject()) : nullptr;
		const UWidget* Meter = Plate ? Plate->GetWidgetFromName(TEXT("Meter")) : nullptr;
		return Meter && Material && Meter->IsVisible() == (Remaining > 0) &&
			PlateText(Plate, TEXT("HealthValue")) == FText::AsNumber(Remaining).ToString() &&
			FMath::IsNearlyEqual(Material->K2_GetScalarParameterValue(TEXT("Health")), float(Remaining) / Max) &&
			Material->K2_GetVectorParameterValue(TEXT("Primary")).Equals(UArenaUIColorLibrary::GetTeamColor(Team,
				EArenaFactionColorRole::Primary));
	}

	bool IsFloatingNumberVisible(UArenaTargetPlate* Plate, FName Field)
	{
		const UWidget* Text = Plate ? Plate->GetWidgetFromName(Field) : nullptr;
		const UWidget* Group = Plate ? Plate->GetWidgetFromName(TEXT("PlateAndHits")) : nullptr;
		return Text && Group && Plate->IsVisible() && Group->GetRenderOpacity() > 0.0f && Text->GetRenderOpacity() > 0.0f;
	}

	bool NoNumbers(UArenaTargetPlate* Plate)
	{
		return Plate && !Plate->IsAnyAnimationPlaying() && PlateText(Plate, TEXT("Damage1")).IsEmpty() &&
			PlateText(Plate, TEXT("Damage2")).IsEmpty() && PlateText(Plate, TEXT("Damage3")).IsEmpty();
	}

	void ApplyAttribute(AArenaPlayerController* PC, AArenaCharacter* Target, const FGameplayAttribute& Attribute, float Amount)
	{
		UGameplayEffect* Effect = NewObject<UGameplayEffect>();
		Effect->DurationPolicy = EGameplayEffectDurationType::Instant;
		FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = Attribute;
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FScalableFloat(Amount);
		UArenaAbilitySystemComponent* Source = PC->GetArenaAbilitySystemComponent();
		FGameplayEffectSpec Spec(Effect, Source->MakeEffectContext(), 1.0f);
		Source->ApplyGameplayEffectSpecToTarget(Spec, Target->GetArenaAbilitySystemComponent());
	}

	bool IsPlateLoopback()
	{
		const TCHAR* Args = FCommandLine::Get();
		FString Bind;
		return FParse::Param(Args, TEXT("ArenaGymLoopback")) && FParse::Param(Args, TEXT("NoSteam")) &&
			FParse::Value(Args, TEXT("MULTIHOME="), Bind) && Bind == TEXT("127.0.0.1");
	}

	/** A late client signals that its initial reading was correct by moving its own pawn. */
	class FPlateLoopback : public IAutomationLatentCommand
	{
	public:
		explicit FPlateLoopback(FAutomationTestBase* InTest)
			: Test(InTest)
		{
		}

		virtual bool Update() override
		{
			if (GetCurrentRunTime() > 115.0)
			{
				Test->AddError(TEXT("Timed out during late join. ") + Status);
				return true;
			}
			if (FinishAt > 0.0)
			{
				return GetCurrentRunTime() >= FinishAt;
			}
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (Context.WorldType != EWorldType::Game || !World || !World->GetMapName().EndsWith(TEXT("CombatGym")) ||
					!World->HasBegunPlay() || !World->GetNetDriver())
				{
					continue;
				}

				auto* Local = Cast<AArenaPlayerController>(World->GetFirstPlayerController());
				if (!Local || !Local->GetPawn() || !Local->GetArenaAbilitySystemComponent())
				{
					return false;
				}
				AArenaCharacter* Target = nullptr;
				UArenaTargetPlate* Plate = FindPlate(Local, TEXT("PACER"), &Target);
				if (!Plate || !Target)
				{
					return false;
				}
				Status = FString::Printf(TEXT("PACER HP %s, first hit %s, initial %d"), *PlateText(Plate, TEXT("HealthValue")),
					*PlateText(Plate, TEXT("Damage1")), bInitial);
				UNetDriver* Driver = World->GetNetDriver();
				const bool bHost = World->GetNetMode() == NM_ListenServer;
				if (bHost && !bInitial)
				{
					if (!CheckReading(Plate, 100))
					{
						return false;
					}
					Test->TestTrue(TEXT("Wound PACER before the client joins"), Driver->ClientConnections.IsEmpty());
					ApplyAttribute(Local, Target, UArenaHealthSet::GetDamageAttribute(), 31.0f);
					bInitial = Test->TestTrue(TEXT("Host displays 69 HP"), CheckReading(Plate, 69));
					UE_LOG(LogArena, Display, TEXT("Gym loopback ready for late join"));
					return !bInitial;
				}

				UNetConnection* Connection = bHost && Driver->ClientConnections.Num() == 1 ?
					Driver->ClientConnections[0].Get() : Driver->ServerConnection.Get();
				if (!Connection || Connection->LowLevelGetRemoteAddress(false) != TEXT("127.0.0.1"))
				{
					return false;
				}
				if (bHost)
				{
					auto* Remote = Cast<AArenaPlayerController>(Connection->PlayerController);
					if (!Remote || !Remote->GetPawn() || !Remote->GetArenaAbilitySystemComponent())
					{
						return false;
					}
					const double Y = Remote->GetPawn()->GetActorLocation().Y;
					if (!SpawnY.IsSet())
					{
						SpawnY = Y;
					}
					if (Y - SpawnY.GetValue() > 55.0)
					{
						ApplyAttribute(Remote, Target, UArenaHealthSet::GetDamageAttribute(), 14.0f);
						Test->TestTrue(TEXT("Host sees remote damage without another pop"), CheckReading(Plate, 55) &&
							PlateText(Plate, TEXT("Damage1")) == TEXT("-31") && PlateText(Plate, TEXT("Damage2")).IsEmpty());
						Test->AddInfo(FString::Printf(TEXT("PACER after remote hit, HP %s, host hit %s"),
							*PlateText(Plate, TEXT("HealthValue")), *PlateText(Plate, TEXT("Damage1"))));
						FinishAt = GetCurrentRunTime() + 7.0;
					}
				}
				else if (!bInitial)
				{
					if (CheckReading(Plate, 69))
					{
						Test->TestTrue(TEXT("Joining a wounded target does not replay damage"), NoNumbers(Plate));
						Test->AddInfo(Status);
						bInitial = true;
					}
				}
				else if (CheckReading(Plate, 55) && PlateText(Plate, TEXT("Damage1")) == TEXT("-14"))
				{
					Test->AddInfo(Status);
					Test->TestTrue(TEXT("Only the new hit reaches the late client"), PlateText(Plate, TEXT("Damage2")).IsEmpty());
					FinishAt = GetCurrentRunTime() + 1.0;
				}
				else
				{
					Local->GetPawn()->AddMovementInput(FVector::RightVector);
				}
			}
			return false;
		}

	private:
		FAutomationTestBase* Test;
		TOptional<double> SpawnY;
		double FinishAt = 0.0;
		bool bInitial = false;
		FString Status;
	};

	struct FPlaySession
	{
		TArray<FNetDriverDefinition> Drivers = GEngine->NetDriverDefinitions;

		~FPlaySession()
		{
			GEngine->NetDriverDefinitions = Drivers;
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

	/** Real map, game mode, GAS, overlaps and owner RPCs. No debug awards or synthetic death notifications. */
	class FTrainingRun : public IAutomationLatentCommand
	{
	public:
		FTrainingRun(FAutomationTestBase* InTest, bool bInRemote, EDrill InDrill)
			: Test(InTest)
			, bRemote(bInRemote)
			, Drill(InDrill)
			, bRender(!bInRemote && FParse::Param(FCommandLine::Get(), TEXT("ArenaGymScreens")))
		{
		}

		virtual ~FTrainingRun()
		{
			FWorldDelegates::OnWorldPostActorTick.Remove(RefundHook);
			if (ObservedShop.IsValid())
			{
				ObservedShop->OnPurchaseCompleted.Remove(ConfirmationHook);
			}
		}

		virtual bool Update() override;

	private:
		enum class EStage : uint8
		{
			Ready,
			Patrol,
			Cameras,
			PickUp,
			Open,
			Inspect,
			Purchase,
			Bounce,
			InterruptedReset,
			Reset,
			Refund,
			ConcurrentRefund,
			Rebuild,
			FullHealth,
			Burn,
			Heal,
			GateA,
			GateB,
			Approach,
			Launch,
			Landing,
			Hit,
			Respawn,
			BurnOut,
			Recovery,
			FixedRespawn,
			EquipDrill,
			BankDrill,
			Staging,
			Pursuit,
			SpiderFire,
			RefundCooldown,
			PlateReady,
			PlateInspect,
			PlateHit,
			PlateBurst,
			PlateClear,
			PlateHeal,
			PlateLethal,
			PlateRespawn,
			PlateFractional,
			ExternalBuy,
			ExternalOpen,
			ExternalEdit,
			ExternalBlocked,
			ExternalReset,
			ExternalReplacement,
		};

		void Next(EStage Step, UWorld* World)
		{
			Stage = Step;
			StepTime = World->GetTimeSeconds();
			LastProgress = GetCurrentRunTime();
		}

		bool RunDrill(AArenaPlayerController* PC, float Elapsed);
		bool RunTargetPlate(AArenaPlayerController* PC, AArenaPlayerController* Host, AArenaPlayerController* Local, float Elapsed);

		void CheckFixedTargets(UWorld* Server, UWorld* World) const
		{
			for (const FString& Name : {FString(TEXT("FIX-10")), FString(TEXT("FIX-20")), FString(TEXT("FIX-30"))})
			{
				const auto* Point = Find<AArenaGymPatrolPoint>(Server, FName(*(TEXT("Gym.Bot.") + Name)));
				const AArenaCharacter* Target = nullptr;
				for (const AArenaCharacter* Character : TActorRange<AArenaCharacter>(World))
				{
					const AArenaPlayerState* State = Character->GetPlayerState<AArenaPlayerState>();
					if (State && State->IsABot() && State->GetPlayerName() == Name)
					{
						Target = Character;
						break;
					}
				}
				Test->TestTrue(FString::Printf(TEXT("%s stays on its mark on %s"), *Name, World == Server ? TEXT("server") : TEXT("client")),
					Point && Target && Point->PatrolSpeed == 0.0f && Point->EndOffset.IsNearlyZero() &&
					FVector::Dist2D(Target->GetActorLocation(), Point->GetActorLocation()) < 2.0 &&
					Target->GetVelocity().SizeSquared2D() < 1.0);
			}
		}

		void Capture(UWorld* World, const FString& Name, bool bSceneOnly = false) const
		{
			if (!bRender)
			{
				return;
			}
			TSharedPtr<SViewport> Viewport = World->GetGameViewport()->GetGameViewportWidget();
			TArray<FColor> Pixels;
			FIntVector Size = FIntVector::ZeroValue;
			if (bSceneOnly)
			{
				FViewport* Scene = World->GetGameViewport()->Viewport;
				if (!Scene || !GetViewportScreenShot(Scene, Pixels))
				{
					Test->AddError(TEXT("Failed to read training scene"));
					return;
				}
				Size = FIntVector(Scene->GetSizeXY().X, Scene->GetSizeXY().Y, 1);
			}
			else if (!Viewport || !FSlateApplication::Get().TakeScreenshot(Viewport.ToSharedRef(), Pixels, Size))
			{
				Test->AddError(TEXT("Failed to capture training viewport"));
				return;
			}
			for (FColor& Pixel : Pixels)
			{
				Pixel.A = 255;
			}
			TArray64<uint8> Image;
			FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, Image);
			const FString File = FPaths::ProjectSavedDir() / TEXT("Automation/CombatGym") / (Name + TEXT(".png"));
			Test->TestTrue(TEXT("Saved training viewport"), FFileHelper::SaveArrayToFile(Image, *File));
			Test->AddInfo(FString::Printf(TEXT("Captured %s (%d x %d)"), *File, Size.X, Size.Y));
		}

		void Shoot(AArenaPlayerController* PC, FVector Origin, FRotator Aim)
		{
			UArenaProgressionComponent* Progression = PC->GetArenaPlayerState()->GetProgression();
			Blade = Cast<AArenaReturningShuriken>(UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(PC,
				FTransform(Aim, Origin), Progression->Resolve(EArenaTalentSlot::Primary).Grenade, PC->PlayerState, PC->GetPawn()));
			Test->TestTrue(TEXT("Production blade spawned"), Blade.IsValid());
		}

		FAutomationTestBase* Test;
		const bool bRemote;
		const EDrill Drill;
		const bool bRender;
		EStage Stage = EStage::Ready;
		float StepTime = 0.0f;
		double LastProgress = 0.0;
		bool bResized = false;
		int32 CameraIndex = 0;
		int32 PurchaseIndex = 0;
		float FirstDamage = -1.0f;
		float Apex = 0.0f;
		int32 BouncesSeen = 0;
		bool bFollowedPath = false;
		bool bFixedRespawned = false;
		TWeakObjectPtr<AActor> Spider;
		FString Status;
		FVector OldPosition = FVector::ZeroVector;
		double MaxPatrolDistance = 0.0;
		TWeakObjectPtr<AArenaGymBotController> Bot;
		TWeakObjectPtr<AArenaGymBotController> FixedBot;
		TWeakObjectPtr<APawn> OldBot;
		TWeakObjectPtr<APawn> OldFixedPawn;
		TWeakObjectPtr<APawn> OldPawn;
		TWeakObjectPtr<AArenaReturningShuriken> Blade;
		TWeakObjectPtr<ACameraActor> Camera;
		TWeakObjectPtr<UArenaProgressionComponent> ObservedShop;
		FDelegateHandle RefundHook;
		FDelegateHandle ConfirmationHook;
		TOptional<EArenaPurchaseResult> Confirmation;
		bool bIssuedRefund = false;
		bool bReopened = false;
		FArenaProgressionSnapshot EditableBuild;
	};

	bool FTrainingRun::Update()
	{
		if (GetCurrentRunTime() - LastProgress > 50.0)
		{
			Test->AddError(FString::Printf(TEXT("Gym stage %d timed out. %s"), int32(Stage), *Status));
			return true;
		}

		UWorld* Server = nullptr;
		UWorld* Client = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || !World || !World->HasBegunPlay())
			{
				continue;
			}
			if (World->GetNetMode() == (bRemote ? NM_ListenServer : NM_Standalone))
			{
				Server = World;
			}
			if (World->GetNetMode() == (bRemote ? NM_Client : NM_Standalone))
			{
				Client = World;
			}
		}
		if (!Server || !Client || !Server->GetAuthGameMode<AArenaCombatGymMode>() || !Client->GetGameViewport())
		{
			return false;
		}

		auto* Local = Cast<AArenaPlayerController>(Client->GetFirstPlayerController());
		AArenaPlayerController* PC = nullptr;
		AArenaPlayerController* Host = nullptr;
		for (FConstPlayerControllerIterator It = Server->GetPlayerControllerIterator(); It; ++It)
		{
			if (AArenaPlayerController* Controller = Cast<AArenaPlayerController>(It->Get()))
			{
				if (Controller->IsLocalController())
				{
					Host = Controller;
				}
				if (bRemote != Controller->IsLocalController())
				{
					PC = Controller;
				}
			}
		}
		if (!PC || !Local || !Host || !PC->GetArenaPlayerState() || !Local->GetArenaPlayerState() || !Host->GetArenaPlayerState())
		{
			return false;
		}

		auto* Shop = PC->GetArenaPlayerState()->GetProgression();
		auto* LocalShop = Local->GetArenaPlayerState()->GetProgression();
		auto* Pawn = PC->GetPawn<AArenaCharacter>();
		const auto& State = Shop->GetSnapshot();
		const auto& Owner = LocalShop->GetSnapshot();
		const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Pawn);
		Status = FString::Printf(TEXT("Server %s at %s, HP %.0f, points %d/%d, can shop %d/%d, owner %s, bot %s"),
			*GetNameSafe(Pawn), Pawn ? *Pawn->GetActorLocation().ToString() : TEXT("-"), Health ? Health->GetHealth() : -1.0f,
			State.Balance, Owner.Balance, Shop->CanShop(), LocalShop->CanShop(), *GetNameSafe(Owner.Avatar),
			Bot.IsValid() ? *GetNameSafe(Bot->GetPawn()) : TEXT("-"));
		if (!Pawn || !Health || !Shop->GetDefinition() || !LocalShop->GetDefinition() || !Owner.Avatar || Owner.Avatar != Local->GetPawn() ||
			!Shop->CanShop() || !LocalShop->CanShop())
		{
			return false;
		}
		if (bRender && !bResized)
		{
			if (TSharedPtr<SWindow> Window = Client->GetGameViewport()->GetWindow())
			{
				Window->Resize(FVector2D(1920, 1080));
				bResized = true;
			}
			return false;
		}

		const float Elapsed = Server->GetTimeSeconds() - StepTime;
		auto Visit = [&](FName Tag)
		{
			AArenaGymStation* Station = Find<AArenaGymStation>(Server, Tag);
			if (Test->TestNotNull(*Tag.ToString(), Station))
			{
				FVector Location = Station->GetActorLocation();
				// All visited stations in the drill are on the ground floor.
				Location.Z = 100.0;
				Pawn->GetCharacterMovement()->StopMovementImmediately();
				Pawn->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
				Pawn->ForceNetUpdate();
			}
		};

		switch (Stage)
		{
		case EStage::Ready:
			{
				if (Elapsed < 1.0f || !Pawn->GetCharacterMovement()->IsMovingOnGround())
				{
					return false;
				}
				Test->AddInfo(Status);
				Test->AddInfo(FString::Printf(TEXT("Spawn camera %s"), *Local->PlayerCameraManager->GetCameraLocation().ToString()));
				bool bActiveFire = false;
				for (const AArenaGroundAreaEffect* Area : TActorRange<AArenaGroundAreaEffect>(Server))
				{
					bActiveFire |= !Area->GetCells().IsEmpty() && !Area->GetVisualCells().IsEmpty();
				}
				Test->TestTrue(TEXT("Fire has live damage and visual cells"), bActiveFire);
				Test->TestTrue(TEXT("Training shop at first spawn with zero points"), Shop->HasTrainingAccess() &&
					LocalShop->HasTrainingAccess() && State.Balance == 0 && Owner.Balance == 0);
				Test->TestEqual(TEXT("Human team"), PC->GetArenaPlayerState()->GetTeamId(), 2);
				Test->TestEqual(TEXT("One training menu grant"), CountInputs(Local, TEXT("InputTag.OpenLoadoutMenu")), 1);
				UClass* TrainingClass = LoadClass<UGameplayEffect>(nullptr,
					TEXT("/Game/Blueprints/AbilitySystem/GameplayEffects/GE_CombatGymCanShop.GE_CombatGymCanShop_C"));
				if (!Test->TestNotNull(TEXT("Dedicated training shop GE"), TrainingClass))
				{
					return true;
				}
				const UGameplayEffect* TrainingEffect = GetDefault<UGameplayEffect>(TrainingClass);
				Test->TestTrue(TEXT("The training GE grants shopping and training access until removal"),
					TrainingEffect->DurationPolicy == EGameplayEffectDurationType::Infinite && TrainingEffect->GetGrantedTags().Num() == 2 &&
					TrainingEffect->GetGrantedTags().HasTagExact(ArenaGameplayTags::Gameplay_Progression_CanRefund) &&
					TrainingEffect->GetGrantedTags().HasTagExact(ArenaGameplayTags::Gameplay_Progression_CanShop));
				const auto* ServerASC = PC->GetArenaAbilitySystemComponent();
				const auto* OwnerASC = Local->GetArenaAbilitySystemComponent();
				Test->TestEqual(TEXT("A human starts with one training GE"), ServerASC->GetGameplayEffectCount(TrainingClass, nullptr), 1);
				Test->TestTrue(TEXT("Training grants permission on both peers"),
					ServerASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanShop) &&
					OwnerASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanShop));
				Test->TestFalse(TEXT("Training permission never grants chamber immunity"),
					ServerASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity) || OwnerASC->HasMatchingGameplayTag(TAG_Gameplay_DamageImmunity));
				Test->TestEqual(TEXT("One primary"), CountInputs(PC, TEXT("InputTag.Grenade.Primary")), 1);
				Test->TestEqual(TEXT("One secondary"), CountInputs(PC, TEXT("InputTag.Grenade.Special")), 1);
				Test->TestEqual(TEXT("No movement on arrival"), CountInputs(PC, TEXT("InputTag.Mobility")), 0);
				Test->TestEqual(TEXT("No summon on arrival"), CountInputs(PC, TEXT("InputTag.Deploy")), 0);

				int32 MovingTargets = 0;
				int32 FixedTargets = 0;
				for (AArenaGymBotController* Target : TActorRange<AArenaGymBotController>(Server))
				{
					if (Target->GetPawn() && Target->GetPlayerState<AArenaPlayerState>())
					{
						auto* TargetState = Target->GetPlayerState<AArenaPlayerState>();
						if (Target->IsActorTickEnabled())
						{
							++MovingTargets;
						}
						else
						{
							++FixedTargets;
							if (TargetState->GetPlayerName() == TEXT("FIX-20"))
							{
								FixedBot = Target;
							}
						}
						Test->TestTrue(TEXT("Live enemy target"), TargetState->IsABot() && TargetState->GetTeamId() == 1 &&
							!TargetState->GetProgression()->CanShop() && !TargetState->GetProgression()->HasTrainingAccess());
						Test->TestFalse(TEXT("Training bots do not receive the shopping tag"),
							TargetState->GetArenaAbilitySystemComponent()->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanShop));
						if (TargetState->GetPlayerName().Contains(TEXT("PACER")))
						{
							Bot = Target;
							OldBot = Target->GetPawn();
							OldPosition = OldBot->GetActorLocation();
						}
					}
				}
				if (!Test->TestEqual(TEXT("All four patrol lines populated"), MovingTargets, 4) ||
					!Test->TestEqual(TEXT("Three fixed targets without patrol ticks"), FixedTargets, 3) ||
					!Test->TestTrue(TEXT("Resolved stationary target"), FixedBot.IsValid()) ||
					!Test->TestTrue(TEXT("Resolved nearest bot"), OldBot.IsValid()))
				{
					return true;
				}
				CheckFixedTargets(Server, Server);
				Next(EStage::Patrol, Server);
				break;
			}
		case EStage::Patrol:
			{
				// PACER can turn around and be back at the starting sample by the end of this window.
				const double Distance = OldBot.IsValid() ? FVector::Dist2D(OldPosition, OldBot->GetActorLocation()) : 0.0;
				MaxPatrolDistance = FMath::Max(MaxPatrolDistance, Distance);
				if (Elapsed < (bRender ? 2.0f : 0.9f))
				{
					break;
				}
				Test->AddInfo(FString::Printf(TEXT("PACER displacement over %.2f s: peak %.1f cm, final %.1f cm"),
					Elapsed, MaxPatrolDistance, Distance));
				Test->TestTrue(TEXT("Moving target traversed its lane"), OldBot.IsValid() && MaxPatrolDistance > 40.0);
				CheckFixedTargets(Server, Client);
				if (Drill == EDrill::ExternalUpgrade)
				{
					Visit(TEXT("Gym.FullCharge"));
					Next(EStage::ExternalBuy, Server);
				}
				else if (Drill == EDrill::TargetPlate)
				{
					Next(EStage::PlateReady, Server);
				}
				else if (Drill == EDrill::Cover)
				{
					Visit(TEXT("Gym.FullCharge"));
					Next(EStage::EquipDrill, Server);
				}
				else
				{
					Capture(Client, TEXT("Entry"));
					Next(EStage::Cameras, Server);
				}
			}
			break;
		case EStage::Cameras:
			{
				if (bRender)
				{
					const TArray<FString> Views = {TEXT("Overview"), TEXT("OverviewTop"), TEXT("Court"), TEXT("FixedTargets"), TEXT("RicochetView"),
						TEXT("LaunchView"), TEXT("Portal"), TEXT("Entrance"), TEXT("ResetAndOrb"), TEXT("Heat")};
					if (Camera.IsValid())
					{
						if (Elapsed < 1.2f)
						{
							return false;
						}
						Capture(Client, Views[CameraIndex], true);
						Local->SetViewTarget(Pawn);
						Camera->Destroy();
						Camera.Reset();
						++CameraIndex;
					}
					if (CameraIndex < Views.Num())
					{
						const FName Tag(*(TEXT("Gym.Camera.") + Views[CameraIndex]));
						const ACameraActor* Reference = Find<ACameraActor>(GEditor->GetEditorWorldContext().World(), Tag);
						if (!Test->TestNotNull(TEXT("Training survey camera"), Reference))
						{
							return true;
						}
						Camera = Client->SpawnActor<ACameraActor>(Reference->GetActorLocation(), Reference->GetActorRotation());
						Camera->GetCameraComponent()->SetFieldOfView(Reference->GetCameraComponent()->FieldOfView);
						Local->SetViewTarget(Camera.Get());
						Next(EStage::Cameras, Server);
						return false;
					}
				}
				Visit(TEXT("Gym.FullCharge"));
				Next(EStage::PickUp, Server);
				break;
			}
		case EStage::PickUp:
			if (Elapsed >= 0.45f)
			{
				Test->AddInfo(Status);
				Test->TestTrue(TEXT("One charge pickup, owner only"), Owner.Balance == 35 && State.Balance == 35 &&
					(!bRemote || Host->GetArenaPlayerState()->GetProgression()->GetSnapshot().Balance == 0));
				const auto* Charge = Find<AArenaGymStation>(Client, TEXT("Gym.FullCharge"));
				Test->TestTrue(TEXT("Consumed orb hidden on owner"), Charge && Charge->IsHidden());
				Local->InputKey(FInputKeyEventArgs(Client->GetGameViewport()->Viewport, FInputDeviceId::CreateFromInternalId(0),
					EKeys::H, IE_Pressed, FPlatformTime::Cycles64()));
				Next(EStage::Open, Server);
			}
			break;
		case EStage::Open:
			Local->InputKey(FInputKeyEventArgs(Client->GetGameViewport()->Viewport, FInputDeviceId::CreateFromInternalId(0),
				EKeys::H, IE_Released, FPlatformTime::Cycles64()));
			if (Drill == EDrill::ExternalUpgrade)
			{
				Next(bReopened ? EStage::ExternalReplacement : EStage::ExternalEdit, Server);
			}
			else
			{
				Next(EStage::Inspect, Server);
			}
			break;
		case EStage::Inspect:
			if (Elapsed > 0.8f)
			{
				if (UArenaTalentScreen* Screen = Menu(Client))
				{
					UTextBlock* Rules = Cast<UTextBlock>(Screen->GetWidgetFromName(TEXT("MatchRules")));
					Test->TestTrue(TEXT("Menu describes training reset"), Rules && Rules->GetText().ToString().Contains(TEXT("RESET")));
					const FGameplayTag MenuOpen = FGameplayTag::RequestGameplayTag(TEXT("Ability.Type.Interface.OpenTalentTree"));
					const UArenaAbilitySystemComponent* LocalASC = Local->GetArenaAbilitySystemComponent();
					Test->TestTrue(TEXT("H activates the menu ability in training"), LocalASC->HasMatchingGameplayTag(MenuOpen));
					Capture(Client, TEXT("Talents"));
					Screen->CloseShop();
					Test->TestFalse(TEXT("Closing the training screen ends the ability"), LocalASC->HasMatchingGameplayTag(MenuOpen));
					Next(EStage::Purchase, Server);
				}
				else if (Elapsed > 4.0f)
				{
					Test->AddError(TEXT("First-spawn H did not open training menu"));
					return true;
				}
			}
			break;
		case EStage::Purchase:
			{
				static const FName Choices[] = {TEXT("Bounce1"), TEXT("Roll"), TEXT("Spider")};
				if (Owner.Owned.Num() == PurchaseIndex && PurchaseIndex < UE_ARRAY_COUNT(Choices))
				{
					LocalShop->RequestPurchase(Choices[PurchaseIndex++]);
					Next(EStage::Purchase, Server);
				}
				else if (Owner.Owned.Num() == UE_ARRAY_COUNT(Choices))
				{
					// Wait through the pickup's entire respawn while standing on the pedestal.
					const auto* Charge = Find<AArenaGymStation>(Client, TEXT("Gym.FullCharge"));
					if (Charge && !Charge->IsHidden())
					{
						Test->TestTrue(TEXT("Standing on an orb does not farm charge"), Owner.Balance == 26 && State.Balance == 26);
						Test->TestEqual(TEXT("Mobility is granted once"), CountInputs(PC, TEXT("InputTag.Mobility")), 1);
						Test->TestEqual(TEXT("Summon is granted once"), CountInputs(PC, TEXT("InputTag.Deploy")), 1);
						CheckSkillIcons(*Test, Client, LocalShop);
						Shoot(PC, FVector(0.0, -1785.0, 126.0), FRotator(0.0, 90.0, 0.0));
						Test->TestTrue(TEXT("Data-driven one bounce"), Blade.IsValid() && Blade->GetRemainingBounces() == 1);
						Next(EStage::Bounce, Server);
					}
				}
				break;
			}
		case EStage::Bounce:
			if (Blade.IsValid() && Blade->GetRemainingBounces() == 0)
			{
				Test->TestTrue(TEXT("Reflect off physical right bank towards left bank"), Blade->GetActorForwardVector().Y < -0.95);
				Visit(TEXT("Gym.Reset"));
				Next(EStage::InterruptedReset, Server);
			}
			else if (!Blade.IsValid() || Elapsed > 1.0f)
			{
				Test->AddError(TEXT("Blade did not reflect in the authored lane"));
				return true;
			}
			break;
		case EStage::InterruptedReset:
			if (Elapsed > 0.25f)
			{
				Visit(TEXT("Gym.SmallCharge"));
				Next(EStage::Reset, Server);
			}
			break;
		case EStage::Reset:
			if (Elapsed > 1.1f)
			{
				Test->TestTrue(TEXT("Leaving pad cancels refund and small orb adds five"), Owner.Balance == 31 &&
					State.Balance == 31 && State.Owned.Num() == 3);
				Visit(TEXT("Gym.Reset"));
				Next(EStage::Refund, Server);
			}
			break;
		case EStage::Refund:
			if (Elapsed > 1.5f)
			{
				Test->AddInfo(Status);
				Test->TestTrue(TEXT("Server and owner have the restored base definitions and grants"),
					PC->FindComponentByClass<UArenaInventoryManagerComponent>()->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot::Primary)) && PC->FindComponentByClass<UArenaInventoryManagerComponent>()->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot::Secondary)) &&
					Local->FindComponentByClass<UArenaInventoryManagerComponent>()->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot::Primary)) && Local->FindComponentByClass<UArenaInventoryManagerComponent>()->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot::Secondary)));
				Test->TestTrue(TEXT("Full refund once"), State.Balance == 40 && Owner.Balance == 40 && Owner.Owned.IsEmpty());
				Test->TestEqual(TEXT("Base inventory remains"), PC->FindComponentByClass<UArenaInventoryManagerComponent>()->GetAllItems().Num(), 2);
				Test->TestEqual(TEXT("Removed old movement"), CountInputs(PC, TEXT("InputTag.Mobility")), 0);
				Test->TestEqual(TEXT("Removed old summon"), CountInputs(PC, TEXT("InputTag.Deploy")), 0);
				CheckSkillIcons(*Test, Client, LocalShop);
				if (bRemote)
				{
					// Issue the real server refund between input dispatch and replication. The client never
					// receives a snapshot with the purchased node, but must still finish waiting for it.
					ObservedShop = LocalShop;
					ConfirmationHook = LocalShop->OnPurchaseCompleted.AddLambda([this](FName Id, EArenaPurchaseResult Result)
					{
						if (Id == TEXT("Bounce1"))
						{
							Confirmation = Result;
						}
					});
					RefundHook = FWorldDelegates::OnWorldPostActorTick.AddWeakLambda(Shop,
						[this, Shop](UWorld* World, ELevelTick TickType, float DeltaSeconds)
						{
							if (World == Shop->GetWorld() && !bIssuedRefund && Shop->GetSnapshot().Owned.Contains(TEXT("Bounce1")))
							{
								bIssuedRefund = Shop->RefundTrainingBuild();
							}
						});
					LocalShop->RequestPurchase(TEXT("Bounce1"));
					Next(EStage::ConcurrentRefund, Server);
					break;
				}
				LocalShop->RequestPurchase(TEXT("Dash"));
				Next(EStage::Rebuild, Server);
			}
			break;
		case EStage::ConcurrentRefund:
			if (Elapsed > 0.8f && (Confirmation.IsSet() || Elapsed > 3.0f))
			{
				FWorldDelegates::OnWorldPostActorTick.Remove(RefundHook);
				LocalShop->OnPurchaseCompleted.Remove(ConfirmationHook);
				ObservedShop.Reset();
				Test->TestTrue(TEXT("Refund supersedes a pending purchase without stalling the client"), bIssuedRefund &&
					Confirmation.IsSet() && Confirmation.GetValue() == EArenaPurchaseResult::Stale &&
					Local->FindComponentByClass<UArenaInventoryManagerComponent>()->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot::Primary)) &&
					Owner.Balance == 40 && State.Balance == 40 && Owner.Owned.IsEmpty() && State.Owned.IsEmpty());
				Test->AddInfo(FString::Printf(TEXT("Refund before replication. Resolved %d. %s"), Confirmation.IsSet(), *Status));
				LocalShop->RequestPurchase(TEXT("Dash"));
				Next(EStage::Rebuild, Server);
			}
			break;
		case EStage::ExternalBuy:
			if (Owner.Balance == 35)
			{
				LocalShop->RequestPurchase(TEXT("Dash"));
				Next(EStage::ExternalOpen, Server);
			}
			break;
		case EStage::ExternalOpen:
			if (Owner.Owned.Contains(TEXT("Dash")) && Elapsed > 0.5f)
			{
				Local->InputKey(FInputKeyEventArgs(Client->GetGameViewport()->Viewport, FInputDeviceId::CreateFromInternalId(0),
					EKeys::H, IE_Pressed, FPlatformTime::Cycles64()));
				Next(EStage::Open, Server);
			}
			break;
		case EStage::ExternalEdit:
		case EStage::ExternalBlocked:
		case EStage::ExternalReplacement:
			if (Elapsed > 0.8f)
			{
				UArenaTalentScreen* Screen = Menu(Client);
				auto* Button = Screen ? Cast<UArenaMenuNavButton>(Screen->GetWidgetFromName(TEXT("Node_Return"))) : nullptr;
				auto* Inventory = PC->FindComponentByClass<UArenaInventoryManagerComponent>();
				auto* Dash = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
				if (!Test->TestTrue(TEXT("The live menu and paid mobility item exist"), Button && Dash && Dash->GetSkillSettings<FArenaMobilitySettings>()))
				{
					return true;
				}
				if (Stage == EStage::ExternalEdit)
				{
					EditableBuild = Owner;
					Test->TestTrue(TEXT("Return starts available"), Button->GetSubtitleText().ToString().Contains(NSLOCTEXT("ArenaTalentScreen", "Available", "Available").ToString()));
					Button->ProcessEvent(Button->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
					Test->TestTrue(TEXT("A valid upgrade opens confirmation"), HasConfirmation(Client));
					const FArenaMobilitySettings Initial = *Dash->GetSkillSettings<FArenaMobilitySettings>();
					FArenaMobilitySettings Changed = Initial;
					Changed.ReturnWindowSeconds = 1.5f;
					Test->TestTrue(TEXT("An external writer restores the same settings on the same instance"),
						Dash->SetSkillSettings(Changed) && Dash->SetSkillSettings(Initial));
					Next(EStage::ExternalBlocked, Server);
					break;
				}

				// Recreate the interval where the owner's inventory arrived before the PlayerState snapshot.
				const auto* LocalInventory = Local->FindComponentByClass<UArenaInventoryManagerComponent>();
				const auto* LocalDash = LocalInventory ? LocalInventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility) : nullptr;
				if (!LocalDash || LocalDash->GetConfigurationRevision() != Dash->GetConfigurationRevision())
				{
					return false;
				}
				{
					TGuardValue<FArenaProgressionSnapshot> Delayed(const_cast<FArenaProgressionSnapshot&>(Owner), EditableBuild);
					LocalShop->OnChanged.Broadcast();
					Test->TestTrue(Stage == EStage::ExternalReplacement ? TEXT("Wait for the new instance binding after reopening") :
						TEXT("Wait for the revised slot after restoring the original values"),
						Button->GetSubtitleText().ToString().Contains(NSLOCTEXT("ArenaTalentScreen", "Syncing", "Syncing").ToString()));
				}
				LocalShop->OnChanged.Broadcast();

				const auto* Rules = Cast<UTextBlock>(Screen->GetWidgetFromName(TEXT("MatchRules")));
				Test->TestTrue(TEXT("An external change blocks upgrades and explains why RESET is unavailable"),
					Button->GetSubtitleText().ToString().Contains(NSLOCTEXT("ArenaTalentScreen", "ExternalEdit", "Changed").ToString()) &&
					Rules && Rules->GetText().EqualTo(NSLOCTEXT("ArenaTalentScreen", "GymRulesBlocked", "Loadout changed. Respawn before using RESET for a refund.")));
				Test->TestFalse(TEXT("An open confirmation cannot survive an external edit"), HasConfirmation(Client));
				Button->ProcessEvent(Button->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
				Test->TestFalse(TEXT("A blocked upgrade cannot open a confirmation"), HasConfirmation(Client));
				Test->TestTrue(TEXT("The paid build and balance stay unchanged on both peers"),
					Owner.Owned == State.Owned && Owner.Owned.Num() == 1 && Owner.Balance == 32 && State.Balance == 32);
				if (Stage == EStage::ExternalReplacement)
				{
					Screen->CloseShop();
					return true;
				}
				Capture(Client, TEXT("ExternalUpgrade"));
				Screen->CloseShop();
				Visit(TEXT("Gym.Reset"));
				Next(EStage::ExternalReset, Server);
			}
			break;
		case EStage::ExternalReset:
			if (Elapsed > 1.5f)
			{
				auto* Inventory = PC->FindComponentByClass<UArenaInventoryManagerComponent>();
				auto* Dash = Inventory->FindGrantedItem(TAG_LoadoutType_Ability_MovementAbility);
				if (!Test->TestTrue(TEXT("RESET protects externally edited items and charge"), Dash && State.Owned.Contains(TEXT("Dash")) &&
					State.Balance == 32 && Owner.Balance == 32))
				{
					return true;
				}
				bool bExplained = false;
				for (TObjectIterator<UArenaProgressionHint> It; It; ++It)
				{
					if (It->GetWorld() == Client && It->IsInViewport())
					{
						const auto* Balance = Cast<UTextBlock>(It->GetWidgetFromName(TEXT("ChargeText")));
						const auto* Action = Cast<UTextBlock>(It->GetWidgetFromName(TEXT("ActionText")));
						const auto* Shortcut = It->GetWidgetFromName(TEXT("Shortcut"));
						bExplained |= It->IsVisible() && Shortcut && Shortcut->IsVisible() && Balance && Action &&
							Balance->GetText().EqualTo(FText::Format(NSLOCTEXT("ArenaTalentScreen", "BalanceOnly", "Charge  {0}"), FText::AsNumber(Owner.Balance))) &&
							Action->GetText().EqualTo(NSLOCTEXT("ArenaTalentScreen", "TalentRefundBlocked", "Talents   ·   Respawn to refund"));
					}
				}
				Test->TestTrue(TEXT("The owner's HUD explains the blocked refund outside the menu"), bExplained);
				Capture(Client, TEXT("ExternalReset"));
				const auto Definition = Dash->GetItemDef();
				Inventory->RemoveItemInstance(Dash);
				Test->TestNotNull(TEXT("Externally replace Dash with an identical item"), Inventory->TryGrantItem(Definition));
				bReopened = true;
				Next(EStage::ExternalOpen, Server);
			}
			break;
		case EStage::Rebuild:
			if (Owner.Owned.Contains(TEXT("Dash")))
			{
				Test->TestEqual(TEXT("Other branch available without duplicate grants"), CountInputs(PC, TEXT("InputTag.Mobility")), 1);
				Visit(TEXT("Gym.Heal"));
				Next(EStage::FullHealth, Server);
			}
			break;
		case EStage::FullHealth:
			if (Elapsed > 0.3f)
			{
				auto* Kit = Find<AArenaGymStation>(Server, TEXT("Gym.Heal"));
				Test->TestTrue(TEXT("Healthy players do not consume healing"), Kit && !Kit->IsHidden());
				Visit(TEXT("Gym.Fire"));
				Next(EStage::Burn, Server);
			}
			break;
		case EStage::Burn:
			if (Elapsed > 0.4f && FirstDamage < 0.0f)
			{
				FirstDamage = Health->GetMaxHealth() - Health->GetHealth();
				Test->TestTrue(TEXT("Entered live incendiary cells"), FirstDamage > 0.0f);
			}
			if (Elapsed > 1.2f)
			{
				Test->AddInfo(Status);
				Test->TestTrue(TEXT("Additional periodic fire damage"), Health->GetMaxHealth() - Health->GetHealth() > FirstDamage);
				Capture(Client, TEXT("Fire"));
				Visit(TEXT("Gym.Heal"));
				Next(EStage::Heal, Server);
			}
			break;
		case EStage::Heal:
			if (Elapsed > 0.55f)
			{
				const auto* Kit = Find<AArenaGymStation>(Client, TEXT("Gym.Heal"));
				Test->TestTrue(TEXT("Health effect restored HP"), Health->GetHealth() == Health->GetMaxHealth());
				Test->TestTrue(TEXT("Healing pickup consumed"), Kit && Kit->IsHidden());
				Visit(TEXT("Gym.Portal.A"));
				Next(EStage::GateA, Server);
			}
			break;
		case EStage::GateA:
		case EStage::GateB:
			if (Elapsed > 0.7f)
			{
				const bool bFirst = Stage == EStage::GateA;
				const auto* Gate = Find<AArenaGymStation>(Server, bFirst ? TEXT("Gym.Portal.A") : TEXT("Gym.Portal.B"));
				Test->AddInfo(Status);
				Test->TestTrue(TEXT("Server and owning player arrive outside return gate"), Gate && Gate->Destination &&
					FVector::Dist2D(Pawn->GetActorLocation(), Gate->Destination->GetActorLocation()) < 100.0 &&
					FVector::Dist2D(Owner.Avatar->GetActorLocation(), Gate->Destination->GetActorLocation()) < 100.0);
				if (bFirst)
				{
					Visit(TEXT("Gym.Portal.B"));
					Next(EStage::GateB, Server);
				}
				else if (bRemote)
				{
					Visit(TEXT("Gym.Launch"));
					Next(EStage::Launch, Server);
				}
				else
				{
					// Walk onto the leading edge, then hold forward through the jump.
					const auto* Pad = Find<AArenaGymStation>(Server, TEXT("Gym.Launch"));
					if (!Test->TestNotNull(TEXT("Launch pad"), Pad))
					{
						return true;
					}
					Pawn->SetActorLocation(Pad->GetActorLocation() + FVector(-510.0, 96.0, 70.0));
					Local->SetControlRotation(FRotator::ZeroRotator);
					Local->InputKey(FInputKeyEventArgs(Client->GetGameViewport()->Viewport, FInputDeviceId::CreateFromInternalId(0),
						EKeys::W, IE_Pressed, FPlatformTime::Cycles64()));
					Next(EStage::Approach, Server);
				}
			}
			break;
		case EStage::Approach:
			if (Pawn->GetCharacterMovement()->IsFalling() && Pawn->GetActorLocation().Z > 150.0)
			{
				Test->AddInfo(Status);
				Next(EStage::Launch, Server);
			}
			else if (Elapsed > 3.0f)
			{
				Test->AddError(FString::Printf(TEXT("Walking onto pad did not launch. %s"), *Status));
				return true;
			}
			break;
		case EStage::Launch:
			Apex = FMath::Max(Apex, float(Pawn->GetActorLocation().Z));
			if (Elapsed > 1.0f && (Pawn->GetCharacterMovement()->IsMovingOnGround() || Elapsed > 4.0f))
			{
				if (!bRemote)
				{
					Local->InputKey(FInputKeyEventArgs(Client->GetGameViewport()->Viewport, FInputDeviceId::CreateFromInternalId(0),
						EKeys::W, IE_Released, FPlatformTime::Cycles64()));
				}
				Test->AddInfo(FString::Printf(TEXT("Apex %.1f. %s"), Apex, *Status));
				Test->TestTrue(TEXT("Launch clears deck edge"), Apex > 570.0f);
				Next(EStage::Landing, Server);
			}
			break;
		case EStage::Landing:
			if (Elapsed > 0.6f)
			{
				const auto* Kit = Find<AArenaGymStation>(Client, TEXT("Gym.Heal"));
				Test->TestTrue(TEXT("Healing pickup respawned"), Kit && !Kit->IsHidden());
				Test->TestTrue(TEXT("Landed on observation deck on server and client"), Pawn->GetActorLocation().Z > 500.0 &&
					Owner.Avatar->GetActorLocation().Z > 500.0 && Pawn->GetCharacterMovement()->IsMovingOnGround());
				Capture(Client, TEXT("Deck"));
				if (!Test->TestTrue(TEXT("Target survived until first shot"), OldBot.IsValid()))
				{
					return true;
				}
				Shoot(PC, OldBot->GetActorLocation() - FVector(135.0, 0.0, 0.0), FRotator::ZeroRotator);
				Next(EStage::Hit, Server);
			}
			break;
		case EStage::Hit:
			if (Elapsed > 1.0f)
			{
				Test->AddInfo(Status);
				Test->TestTrue(TEXT("One enemy elimination gives two charge"), State.Balance == 39 && Owner.Balance == 39);
				Test->TestEqual(TEXT("Team elimination counter"), Server->GetSubsystem<UArenaTeamSubsystem>()->GetTeamTagStackCount(
					2, FGameplayTag::RequestGameplayTag(TEXT("Score.Elimination"))), 1);
				Next(EStage::Respawn, Server);
			}
			break;
		case EStage::Respawn:
			if (Bot.IsValid() && Bot->GetPawn() && Bot->GetPawn() != OldBot.Get())
			{
				const auto* NewHealth = UArenaHealthComponent::FindHealthComponent(Bot->GetPawn());
				Test->TestTrue(TEXT("Target respawns at full HP"), NewHealth && NewHealth->GetHealth() == NewHealth->GetMaxHealth());
				OldPawn = Pawn;
				Visit(TEXT("Gym.Fire"));
				Next(EStage::BurnOut, Server);
			}
			break;
		case EStage::BurnOut:
			if (Pawn != OldPawn.Get())
			{
				Next(EStage::Recovery, Server);
			}
			break;
		case EStage::Recovery:
			if (Elapsed > 0.7f)
			{
				Test->AddInfo(Status);
				Test->TestEqual(TEXT("A new life grants exactly one training permission"),
					PC->GetArenaAbilitySystemComponent()->GetTagCount(ArenaGameplayTags::Gameplay_Progression_CanRefund), 1);
				Test->TestEqual(TEXT("A new life does not stack the training shop tag"),
					PC->GetArenaAbilitySystemComponent()->GetTagCount(ArenaGameplayTags::Gameplay_Progression_CanShop), 1);
				Test->TestTrue(TEXT("Environmental death gives no points and preserves kit"), State.Balance == 39 &&
					Owner.Balance == 39 && Owner.Owned.Contains(TEXT("Dash")) && CountInputs(PC, TEXT("InputTag.Mobility")) == 1);
				Test->TestTrue(TEXT("Back at start on new life"), Pawn->GetActorLocation().X < -2350.0 &&
					Health->GetHealth() == Health->GetMaxHealth());
				Test->TestTrue(TEXT("No match end"), Server->GetAuthGameMode<AArenaCombatGymMode>()->IsMatchInProgress());
				CheckFixedTargets(Server, Server);
				if (!FixedBot.IsValid() || !FixedBot->GetPawn())
				{
					Test->AddError(TEXT("The 20 metre target is missing before the shot"));
					return true;
				}
				OldFixedPawn = FixedBot->GetPawn();
				Shoot(PC, OldFixedPawn->GetActorLocation() - FVector(170.0, 0.0, 0.0), FRotator::ZeroRotator);
				Next(EStage::FixedRespawn, Server);
			}
			break;
		case EStage::FixedRespawn:
			if (Elapsed > 1.0f && FixedBot.IsValid() && FixedBot->GetPawn() && FixedBot->GetPawn() != OldFixedPawn.Get())
			{
				const APawn* Replacement = FixedBot->GetPawn();
				const auto* NewHealth = UArenaHealthComponent::FindHealthComponent(Replacement);
				if (bRemote && !bFixedRespawned)
				{
					// Allow the replicated pawn and player state to arrive before checking the new life.
					bFixedRespawned = true;
					Next(EStage::FixedRespawn, Server);
					return false;
				}
				Test->TestTrue(TEXT("Stationary target respawns healthy without starting patrol"), !FixedBot->IsActorTickEnabled() &&
					NewHealth && NewHealth->GetHealth() == NewHealth->GetMaxHealth());
				Test->TestTrue(TEXT("A fixed target kill grants exactly two points"), State.Balance == 41 && Owner.Balance == 41);
				Test->TestEqual(TEXT("Moving and stationary kills counted once each"), Server->GetSubsystem<UArenaTeamSubsystem>()->GetTeamTagStackCount(
					2, FGameplayTag::RequestGameplayTag(TEXT("Score.Elimination"))), 2);
				CheckFixedTargets(Server, Server);
				if (bRemote)
				{
					CheckFixedTargets(Server, Client);
				}
				Test->AddInfo(FString::Printf(TEXT("FIX-20 back at %s. %s"), *Replacement->GetActorLocation().ToString(), *Status));
				return true;
			}
			break;
		default:
			return Drill == EDrill::TargetPlate ? RunTargetPlate(PC, Host, Local, Elapsed) : RunDrill(PC, Elapsed);
		}
		return false;
	}

	bool FTrainingRun::RunTargetPlate(AArenaPlayerController* PC, AArenaPlayerController* Host,
		AArenaPlayerController* Local, float Elapsed)
	{
		UWorld* Server = PC->GetWorld();
		UWorld* Client = Local->GetWorld();
		const FString Name(TEXT("FIX-20"));
		AArenaCharacter* Target = FixedBot.IsValid() ? FixedBot->GetPawn<AArenaCharacter>() : nullptr;
		UArenaTargetPlate* Plate = FindPlate(Local, Name);
		UArenaTargetPlate* Observer = FindPlate(Host, Name);
		Status += FString::Printf(TEXT(" %s HP %s, hits %s %s %s, observer %s"), *GetNameSafe(Plate),
			*PlateText(Plate, TEXT("HealthValue")), *PlateText(Plate, TEXT("Damage1")), *PlateText(Plate, TEXT("Damage2")),
			*PlateText(Plate, TEXT("Damage3")), *PlateText(Observer, TEXT("HealthValue")));

		switch (Stage)
		{
		case EStage::PlateReady:
			{
				if (!Target || !Plate || !Observer || Elapsed < 0.6f)
				{
					return false;
				}
				const auto* Manager = UArenaIndicatorManagerComponent::GetComponent(Local);
				int32 Count = 0;
				for (UIndicatorDescriptor* Entry : Manager->GetIndicators())
				{
					const auto* Character = Cast<AArenaCharacter>(Entry->GetDataObject());
					if (!Character)
					{
						continue;
					}
					const auto* State = Character->GetPlayerState<AArenaPlayerState>();
					if (State && State->IsABot())
					{
						auto* Readout = Cast<UArenaTargetPlate>(Entry->GetWidget());
						const FString Callsign = State->GetPlayerName();
						Test->TestTrue(TEXT("Name and initial full health for ") + Callsign, CheckReading(Readout, 100) &&
							NoNumbers(Readout) && PlateText(Readout, TEXT("TargetName")) == Callsign);
						++Count;
					}
					else
					{
						Test->TestTrue(TEXT("Human retains standard nameplate"), Entry->GetIndicatorClass().ToSoftObjectPath() ==
							FSoftObjectPath(TEXT("/Game/UI/Indicators/W_Nameplate.W_Nameplate_C")));
					}
				}
				Test->TestEqual(TEXT("One indicator per bot"), Count, 7);
				if (!bRemote)
				{
					// The gym has a fixed opponent team. Exercise the same controller delegate used by team changes.
					int32 Previous = 1;
					for (int32 Team : {int32(INDEX_NONE), 2, 1})
					{
						FixedBot->GetTeamChangedDelegateChecked().Broadcast(FixedBot.Get(), Previous, Team);
						Test->TestTrue(TEXT("Plate follows the indicated pawn's team"), CheckReading(Plate, 100, 100, Team));
						Previous = Team;
					}
				}
				Test->AddInfo(Status);
				const ACameraActor* View = Find<ACameraActor>(GEditor->GetEditorWorldContext().World(), TEXT("Gym.Camera.FixedTargets"));
				if (!Test->TestNotNull(TEXT("Range camera"), View))
				{
					return true;
				}
				Camera = Client->SpawnActor<ACameraActor>(View->GetActorLocation(), View->GetActorRotation());
				Camera->GetCameraComponent()->SetFieldOfView(View->GetCameraComponent()->FieldOfView);
				Local->SetViewTarget(Camera.Get());
				Next(EStage::PlateInspect, Server);
				break;
			}
		case EStage::PlateInspect:
			if (Elapsed > 1.2f && Target)
			{
				Capture(Client, TEXT("BotHealth"));
				ApplyAttribute(PC, Target, UArenaHealthSet::GetDamageAttribute(), 37.0f);
				Next(EStage::PlateHit, Server);
			}
			break;
		case EStage::PlateHit:
			if (Elapsed > 0.18f && Target && CheckReading(Plate, 63) && CheckReading(Observer, 63) &&
				PlateText(Plate, TEXT("Damage1")) == TEXT("-37"))
			{
				Test->AddInfo(Status);
				Test->TestTrue(TEXT("Only the attacker sees damage"), Plate->IsAnyAnimationPlaying() && (!bRemote || NoNumbers(Observer)));
				Test->TestTrue(TEXT("Other indicators retain full health"), CheckReading(FindPlate(Local, TEXT("PACER")), 100));
				if (bRender)
				{
					Test->TestTrue(TEXT("First number visible above the meter"), IsFloatingNumberVisible(Plate, TEXT("Damage1")));
				}
				Capture(Client, TEXT("BotDamage"));
				// Two real damage effects before one network update must still report two independent hits.
				ApplyAttribute(PC, Target, UArenaHealthSet::GetDamageAttribute(), 8.0f);
				ApplyAttribute(PC, Target, UArenaHealthSet::GetDamageAttribute(), 5.0f);
				Next(EStage::PlateBurst, Server);
			}
			break;
		case EStage::PlateBurst:
			if (Elapsed > 0.2f && Target && CheckReading(Plate, 50) && CheckReading(Observer, 50))
			{
				Test->AddInfo(Status);
				Test->TestTrue(TEXT("Independent burst values"), PlateText(Plate, TEXT("Damage2")) == TEXT("-8") &&
					PlateText(Plate, TEXT("Damage3")) == TEXT("-5") && (!bRemote || NoNumbers(Observer)));
				if (bRender)
				{
					Test->TestTrue(TEXT("Concurrent hits are legible"), IsFloatingNumberVisible(Plate, TEXT("Damage2")) &&
						IsFloatingNumberVisible(Plate, TEXT("Damage3")));
				}
				Capture(Client, TEXT("BotBurst"));
				Next(EStage::PlateClear, Server);
			}
			break;
		case EStage::PlateClear:
			if (Elapsed > 1.1f && Target && Plate && !Plate->IsAnyAnimationPlaying())
			{
				Test->TestTrue(TEXT("Numbers fade completely after a burst"), !IsFloatingNumberVisible(Plate, TEXT("Damage1")) &&
					!IsFloatingNumberVisible(Plate, TEXT("Damage2")) && !IsFloatingNumberVisible(Plate, TEXT("Damage3")));
				ApplyAttribute(PC, Target, UArenaHealthSet::GetHealingAttribute(), 16.0f);
				Target->GetArenaAbilitySystemComponent()->AddLooseGameplayTag(TAG_Gameplay_DamageImmunity);
				ApplyAttribute(PC, Target, UArenaHealthSet::GetDamageAttribute(), 10.0f);
				Target->GetArenaAbilitySystemComponent()->RemoveLooseGameplayTag(TAG_Gameplay_DamageImmunity);
				Next(EStage::PlateHeal, Server);
			}
			break;
		case EStage::PlateHeal:
			if (Elapsed > 0.28f && Target && CheckReading(Plate, 66) && CheckReading(Observer, 66))
			{
				Test->AddInfo(Status);
				Test->TestFalse(TEXT("No damage number on healing or immunity"), Plate->IsAnyAnimationPlaying());
				OldFixedPawn = Target;
				Shoot(PC, Target->GetActorLocation() - FVector(170.0, 0.0, 0.0), FRotator::ZeroRotator);
				Next(EStage::PlateLethal, Server);
			}
			break;
		case EStage::PlateLethal:
			if (Elapsed > 0.16f && CheckReading(Plate, 0) && PlateText(Plate, TEXT("Damage1")) == TEXT("-66"))
			{
				Test->AddInfo(Status);
				Test->TestTrue(TEXT("Blade shows remaining health lost once on lethal hit"), Plate->IsAnyAnimationPlaying() &&
					(!bRemote || NoNumbers(Observer)));
				if (bRender)
				{
					Test->TestTrue(TEXT("Last number visible after meter is gone"), IsFloatingNumberVisible(Plate, TEXT("Damage1")));
				}
				Capture(Client, TEXT("BotLethal"));
				Next(EStage::PlateRespawn, Server);
			}
			break;
		case EStage::PlateRespawn:
			if (Target && Target != OldFixedPawn.Get() && CheckReading(Plate, 100) && CheckReading(Observer, 100))
			{
				Test->AddInfo(Status);
				Test->TestTrue(TEXT("Fresh nameplate on respawn"), NoNumbers(Plate) && NoNumbers(Observer) &&
					PlateText(Plate, TEXT("TargetName")) == Name);
				ApplyAttribute(PC, Target, UArenaHealthSet::GetDamageAttribute(), 0.25f);
				Next(EStage::PlateFractional, Server);
			}
			break;
		case EStage::PlateFractional:
			// The health set floors 99.75 to 99. Display the one point lost, not the incoming magnitude.
			if (CheckReading(Plate, 99) && CheckReading(Observer, 99) && !PlateText(Plate, TEXT("Damage1")).IsEmpty())
			{
				Test->AddInfo(Status);
				Test->TestEqual(TEXT("Fractional damage reports the actual health delta"), PlateText(Plate, TEXT("Damage1")),
					FText::AsNumber(-1).ToString());
				Test->TestTrue(TEXT("First hit on the new pawn does not replay previous hits"), PlateText(Plate, TEXT("Damage2")).IsEmpty() &&
					(!bRemote || NoNumbers(Observer)));
				Local->SetViewTarget(Local->GetPawn());
				if (Camera.IsValid())
				{
					Camera->Destroy();
				}
				return true;
			}
			break;
		default:
			Test->AddError(TEXT("Invalid target readout stage"));
			return true;
		}
		return false;
	}

	bool FTrainingRun::RunDrill(AArenaPlayerController* PC, float Elapsed)
	{
		UWorld* World = PC->GetWorld();
		UArenaProgressionComponent* Shop = PC->GetArenaPlayerState()->GetProgression();
		AArenaCharacter* Pawn = PC->GetPawn<AArenaCharacter>();
		switch (Stage)
		{
		case EStage::EquipDrill:
			{
				if (!Test->TestEqual(TEXT("Entry pedestal grants full build budget"), Shop->GetSnapshot().Balance, 35))
				{
					return true;
				}
				for (FName Node : {TEXT("Bounce1"), TEXT("Bounce2"), TEXT("Bounce3"), TEXT("Spider"), TEXT("SpiderFire")})
				{
					Shop->RequestPurchase(Node);
				}
				if (!Test->TestEqual(TEXT("Second drill uses live purchased ranks"), Shop->GetSnapshot().Owned.Num(), 5))
				{
					return true;
				}

				Shoot(PC, FVector(-900.0, -1785.0, 151.0), FRotator(0.0, -60.0, 0.0));
				Test->TestTrue(TEXT("Three bounces available at launch"), Blade.IsValid() && Blade->GetRemainingBounces() == 3);
				Next(EStage::BankDrill, World);
				break;
			}
		case EStage::BankDrill:
			{
				if (!Blade.IsValid() || Elapsed > 2.0f)
				{
					Test->AddError(FString::Printf(TEXT("Shot stopped after %d reflections"), BouncesSeen));
					return true;
				}
				if (Blade->GetRemainingBounces() < 3 - BouncesSeen)
				{
					const bool bLeft = BouncesSeen % 2 == 0;
					++BouncesSeen;
					Test->TestEqual(TEXT("Each wall consumes exactly one reflection"), Blade->GetRemainingBounces(), 3 - BouncesSeen);
					Test->TestTrue(TEXT("Reflection turns the shot back across the lane"),
						bLeft ? Blade->GetActorForwardVector().Y > 0.8 : Blade->GetActorForwardVector().Y < -0.8);
					Test->AddInfo(FString::Printf(TEXT("Bank %d at %s"), BouncesSeen, *Blade->GetActorLocation().ToString()));
					if (BouncesSeen == 3)
					{
						Next(EStage::Staging, World);
					}
				}
				break;
			}
		case EStage::Staging:
			{
				if (!Bot.IsValid() || !Bot->GetPawn() || Bot->GetPawn()->GetActorLocation().Y > -500.0)
				{
					return false;
				}
				// Hold the moving target behind the low wall for a reproducible occluded path request.
				Bot->SetActorTickEnabled(false);
				Bot->GetPawn()->GetMovementComponent()->StopMovementImmediately();
				Pawn->SetActorLocation(FVector(-1310.0, -555.0, 92.0), false, nullptr, ETeleportType::TeleportPhysics);
				PC->SetControlRotation(FRotator::ZeroRotator);
				FHitResult Hit;
				FCollisionQueryParams Params(SCENE_QUERY_STAT(GymCover), false, Pawn);
				Test->TestTrue(TEXT("Authored cover blocks direct line of sight"), World->LineTraceSingleByChannel(
					Hit, Pawn->GetActorLocation(), Bot->GetPawn()->GetActorLocation(), ECC_Visibility, Params) &&
					Hit.GetActor() && Hit.GetActor()->ActorHasTag(TEXT("Gym.Cover")));
				const FGameplayTag Deploy = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Deploy"));
				PC->Input_AbilityInputTagPressed(Deploy);
				PC->Input_AbilityInputTagReleased(Deploy);
				Next(EStage::Pursuit, World);
				break;
			}
		case EStage::Pursuit:
			{
				for (ACharacter* Actor : TActorRange<ACharacter>(World))
				{
					if (Actor->GetInstigator() == Pawn && Actor->FindComponentByClass<UArenaDeploymentBehaviorComponent>())
					{
						Spider = Actor;
						OldPosition = Actor->GetActorLocation();
						Test->AddInfo(FString::Printf(TEXT("Deployed spider at %s"), *OldPosition.ToString()));
						Next(EStage::SpiderFire, World);
						return false;
					}
				}
				if (Elapsed > 2.0f)
				{
					Test->AddError(TEXT("Q did not deploy the purchased spider"));
					return true;
				}
				break;
			}
		case EStage::SpiderFire:
			{
				if (const ACharacter* Agent = Cast<ACharacter>(Spider.Get()))
				{
					const AAIController* AI = Cast<AAIController>(Agent->GetController());
					bFollowedPath |= AI && AI->GetMoveStatus() == EPathFollowingStatus::Moving;
				}
				for (AArenaGroundAreaEffect* Area : TActorRange<AArenaGroundAreaEffect>(World))
				{
					if (Area->GetInstigator() == Pawn && Area->IsDiffusionComplete() && !Area->GetCells().IsEmpty())
					{
						Test->TestTrue(TEXT("Spider used navigation to move around the low wall"), bFollowedPath);
						Test->TestTrue(TEXT("Player-owned fire appeared beyond cover"), OldPosition.X < -810.0 &&
							Area->GetActorLocation().X > -660.0);
						Test->AddInfo(FString::Printf(TEXT("Spider fire at %s in %.2f seconds"), *Area->GetActorLocation().ToString(), Elapsed));
						Capture(World, TEXT("Spider"));
						AArenaGymStation* Pad = Find<AArenaGymStation>(World, TEXT("Gym.Reset"));
						if (!Test->TestNotNull(TEXT("Training refund pad"), Pad))
						{
							return true;
						}
						Pawn->SetActorLocation(Pad->GetActorLocation() + FVector(0, 0, 60), false, nullptr, ETeleportType::TeleportPhysics);
						Next(EStage::RefundCooldown, World);
						return false;
					}
				}
				if (Elapsed > 12.0f)
				{
					Test->AddError(FString::Printf(TEXT("Spider failed to reach the moving target. Path %d, final position %s"),
						bFollowedPath, Spider.IsValid() ? *Spider->GetActorLocation().ToString() : TEXT("expired")));
					return true;
				}
				break;
			}
		case EStage::RefundCooldown:
			if (Elapsed > 1.3f)
			{
				Test->TestTrue(TEXT("Refund removed the spider item"), Shop->GetSnapshot().Owned.IsEmpty() &&
					CountInputs(PC, TEXT("InputTag.Deploy")) == 0);
				Shop->RequestPurchase(TEXT("Drone"));
				Test->TestTrue(TEXT("Unlocked another Q branch"), Shop->GetSnapshot().Owned.Contains(TEXT("Drone")) &&
					CountInputs(PC, TEXT("InputTag.Deploy")) == 1);
				Test->TestTrue(TEXT("Refund does not bypass the shared deployment cooldown"),
					PC->GetArenaAbilitySystemComponent()->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Deploy"))));
				return true;
			}
			break;
		default:
			Test->AddError(TEXT("Invalid combat gym drill stage"));
			return true;
		}
		return false;
	}

	bool Start(FAutomationTestBase* Test, bool bRemote, EDrill Drill = EDrill::Training)
	{
		if (GEditor->PlayWorld)
		{
			Test->AddError(TEXT("End the current PIE session before starting gym automation"));
			return false;
		}

		TSharedRef<FPlaySession> Session = MakeShared<FPlaySession>();
		if (bRemote)
		{
			FNetDriverDefinition Driver;
			Driver.DefName = NAME_GameNetDriver;
			Driver.DriverClassName = TEXT("/Script/OnlineSubsystemUtils.IpNetDriver");
			Driver.DriverClassNameFallback = Driver.DriverClassName;
			GEngine->NetDriverDefinitions.RemoveAll([](const FNetDriverDefinition& Item)
			{
				return Item.DefName == NAME_GameNetDriver;
			});
			GEngine->NetDriverDefinitions.Add(Driver);
		}
		FAutomationEditorCommonUtils::LoadMap(Map);
		auto* Settings = NewObject<ULevelEditorPlaySettings>();
		Settings->SetPlayNetMode(bRemote ? PIE_ListenServer : PIE_Standalone);
		Settings->SetPlayNumberOfClients(bRemote ? 2 : 1);
		Settings->SetRunUnderOneProcess(true);
		int32 Port = 17983;
		FParse::Value(FCommandLine::Get(), TEXT("ArenaTestPort="), Port);
		Settings->SetServerPort(Port);
		// PIE uses the saved primary window size separately. A collapsed window never paints the indicator canvas.
		const FIntPoint WindowSize = bRemote ? FIntPoint(960, 540) : FIntPoint(1920, 1080);
		Settings->NewWindowWidth = WindowSize.X;
		Settings->NewWindowHeight = WindowSize.Y;
		Settings->SetClientWindowSize(WindowSize);
		FRequestPlaySessionParams Request;
		Request.EditorPlaySettings = Settings;
		Request.bAllowOnlineSubsystem = false;
		GEditor->RequestPlaySession(Request);
		ADD_LATENT_AUTOMATION_COMMAND(FTrainingRun(Test, bRemote, Drill));
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session]()
		{
			return Session->Finished();
		}));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaCombatGymSolo, "Arena.CombatGym.Play.Solo", ArenaCombatGymTests::Flags)

bool FArenaCombatGymSolo::RunTest(const FString& Parameters)
{
	return ArenaCombatGymTests::Start(this, false);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaCombatGymRemote, "Arena.CombatGym.Play.Remote", ArenaCombatGymTests::Flags)

bool FArenaCombatGymRemote::RunTest(const FString& Parameters)
{
	return ArenaCombatGymTests::Start(this, true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGymExternalUpgradeSolo, "Arena.CombatGym.ExternalUpgrade.Solo", ArenaCombatGymTests::Flags)

bool FArenaGymExternalUpgradeSolo::RunTest(const FString& Parameters)
{
	return ArenaCombatGymTests::Start(this, false, ArenaCombatGymTests::EDrill::ExternalUpgrade);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGymExternalUpgradeRemote, "Arena.CombatGym.ExternalUpgrade.Remote", ArenaCombatGymTests::Flags)

bool FArenaGymExternalUpgradeRemote::RunTest(const FString& Parameters)
{
	return ArenaCombatGymTests::Start(this, true, ArenaCombatGymTests::EDrill::ExternalUpgrade);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaCombatGymCover, "Arena.CombatGym.Cover.TripleBankAndSpiderPath", ArenaCombatGymTests::Flags)

bool FArenaCombatGymCover::RunTest(const FString& Parameters)
{
	return ArenaCombatGymTests::Start(this, false, ArenaCombatGymTests::EDrill::Cover);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGymTargetPlateSolo, "Arena.CombatGym.TargetPlate.Solo", ArenaCombatGymTests::Flags)

bool FArenaGymTargetPlateSolo::RunTest(const FString& Parameters)
{
	return ArenaCombatGymTests::Start(this, false, ArenaCombatGymTests::EDrill::TargetPlate);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGymTargetPlateRemote, "Arena.CombatGym.TargetPlate.Remote", ArenaCombatGymTests::Flags)

bool FArenaGymTargetPlateRemote::RunTest(const FString& Parameters)
{
	return ArenaCombatGymTests::Start(this, true, ArenaCombatGymTests::EDrill::TargetPlate);
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FArenaGymLateJoin, "Arena.CombatGym.Loopback",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

void FArenaGymLateJoin::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	if (ArenaCombatGymTests::IsPlateLoopback())
	{
		Names.Add(TEXT("WoundedTarget"));
		Commands.Add(TEXT("WoundedTarget"));
	}
}

bool FArenaGymLateJoin::RunTest(const FString& Parameters)
{
	if (!ArenaCombatGymTests::IsPlateLoopback())
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(ArenaCombatGymTests::FPlateLoopback(this));
	return true;
}

#endif
