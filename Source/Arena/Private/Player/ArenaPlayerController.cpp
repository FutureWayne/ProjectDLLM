// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/ArenaPlayerController.h"

#include "UI/HUD/ArenaHUD.h"
#include "UI/Widget/ArenaTargetPlate.h"
#include "ArenaGameplayTags.h"
#include "ArenaLogChannels.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/World.h"
#include "Camera/ArenaPlayerCameraManager.h"
#include "Character/ArenaCharacter.h"
#include "Input/ArenaInputComponent.h"
#include "GameState/ArenaGameState.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Net/UnrealNetwork.h"
#include "Player/ArenaPlayerState.h"
#include "Player/ArenaLocalPlayer.h"
#include "Settings/ArenaSettingsShared.h"
#include "System/ArenaRoomChatSubsystem.h"
#include "System/ArenaSystemStatics.h"
#include "UserSettings/EnhancedInputUserSettings.h"

AArenaPlayerController::AArenaPlayerController(const FObjectInitializer& ObjectInitializer)
{
	InventoryManagerComponent = CreateDefaultSubobject<UArenaInventoryManagerComponent>(TEXT("InventoryManagerComponent"));

	PlayerCameraManagerClass = AArenaPlayerCameraManager::StaticClass();
}

void AArenaPlayerController::BeginKillCamera(APawn* Victim, APawn* Killer)
{
	if (!HasAuthority() || !IsValid(Victim) || Victim != GetPawn())
	{
		return;
	}
	// Keep a distant killer relevant to this connection throughout the death view.
	SetViewTarget(IsValid(Killer) && Killer != Victim ? Killer : Victim);
	ClientStartKillCamera(Victim, Killer);
}

void AArenaPlayerController::ClientStartKillCamera_Implementation(APawn* Victim, APawn* Killer)
{
	if (AArenaPlayerCameraManager* CameraManager = Cast<AArenaPlayerCameraManager>(PlayerCameraManager))
	{
		CameraManager->StartKillCamera(Victim, Killer);
	}
}

void AArenaPlayerController::NotifyEnemyHit(EArenaHitFeedbackType FeedbackType, AActor* Target, float HealthLost)
{
	if (!HasAuthority() || HealthLost <= 0.0f)
	{
		return;
	}

	if (UArenaTargetPlate::UsesTargetPlate(Target))
	{
		ClientNotifyTargetHit(FeedbackType, Target, HealthLost);
	}
	else
	{
		ClientNotifyEnemyHit(FeedbackType);
	}
}

void AArenaPlayerController::ClientNotifyTargetHit_Implementation(EArenaHitFeedbackType FeedbackType, AActor* Target, float HealthLost)
{
	ClientNotifyEnemyHit_Implementation(FeedbackType);
	UArenaTargetPlate::ShowConfirmedDamage(this, Target, HealthLost);
}

void AArenaPlayerController::ClientNotifyEnemyHit_Implementation(EArenaHitFeedbackType FeedbackType)
{
	if (AArenaHUD* ArenaHUD = Cast<AArenaHUD>(GetHUD()))
	{
		ArenaHUD->ShowEnemyHit(FeedbackType);
	}
}

bool AArenaPlayerController::IsRoomChatOpen() const
{
	const UArenaRoomChatSubsystem* Chat = ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(GetLocalPlayer());
	return Chat && Chat->IsEditing();
}

void AArenaPlayerController::Input_AbilityInputTagPressed(FGameplayTag InputTag)
{
	if (IsRoomChatOpen())
	{
		return;
	}
	if (UArenaAbilitySystemComponent* ArenaASC = GetArenaAbilitySystemComponent())
	{
		ArenaASC->AbilityInputTagPressed(InputTag);
	}
}

void AArenaPlayerController::Input_AbilityInputTagReleased(FGameplayTag InputTag)
{
	if (UArenaAbilitySystemComponent* ArenaASC = GetArenaAbilitySystemComponent())
	{
		ArenaASC->AbilityInputTagReleased(InputTag);
	}
}

void AArenaPlayerController::Input_Move(const FInputActionValue& InputActionValue)
{
	const AArenaGameState* GameState = GetWorld()->GetGameState<AArenaGameState>();
	if (IsRoomChatOpen() || (GameState && GameState->IsMatchFinaleGameplayInputBlocked()))
	{
		return;
	}

	APawn* ControlledPawn = GetPawn<APawn>();

	AController* Controller = ControlledPawn ? ControlledPawn->GetController() : nullptr;
	if (Controller)
	{
		const FVector2D Value = InputActionValue.Get<FVector2D>();
		const FRotator MovementRotation(0.0f, Controller->GetControlRotation().Yaw, 0.0f);

		if (Value.X != 0.0f)
		{
			const FVector MovementDirection = MovementRotation.RotateVector(FVector::RightVector);
			ControlledPawn->AddMovementInput(MovementDirection, Value.X);
		}

		if (Value.Y != 0.0f)
		{
			const FVector MovementDirection = MovementRotation.RotateVector(FVector::ForwardVector);
			ControlledPawn->AddMovementInput(MovementDirection, Value.Y);
		}
	}
}

void AArenaPlayerController::Input_LookMouse(const FInputActionValue& InputActionValue)
{
	HandleLookInput(InputActionValue.Get<FVector2D>(), false);
}

void AArenaPlayerController::Input_LookGamepad(const FInputActionValue& InputActionValue)
{
	HandleLookInput(InputActionValue.Get<FVector2D>(), true);
}

void AArenaPlayerController::HandleLookInput(FVector2D Value, bool bGamepad)
{
	const AArenaGameState* GameState = GetWorld()->GetGameState<AArenaGameState>();
	if (IsRoomChatOpen() || (GameState && GameState->IsMatchFinaleGameplayInputBlocked()))
	{
		return;
	}

	APawn* ControlledPawn = GetPawn<APawn>();

	if (!ControlledPawn)
	{
		return;
	}
	
	if (const UArenaLocalPlayer* LocalPlayer = Cast<UArenaLocalPlayer>(GetLocalPlayer()))
	{
		const UArenaSettingsShared* Settings = LocalPlayer->GetSharedSettings();
		const UArenaAbilitySystemComponent* ArenaASC = GetArenaAbilitySystemComponent();
		const bool bTargeting = ArenaASC && ArenaASC->GetAvatarActor() == ControlledPawn && ArenaASC->IsAbilityInputActive(ArenaGameplayTags::InputTag_GrenadeSpecial);
		if (bGamepad)
		{
			Value = Settings->GetGamepadLookDelta(Value, bTargeting, GetWorld()->GetDeltaSeconds());
		}
		else
		{
			Value.X *= Settings->GetMouseSensitivityX() * (Settings->GetInvertHorizontalAxis() ? -1.0 : 1.0);
			Value.Y *= Settings->GetMouseSensitivityY() * (Settings->GetInvertVerticalAxis() ? -1.0 : 1.0);
			if (bTargeting)
			{
				Value *= Settings->GetTargetingMultiplier();
			}
		}
	}

	if (Value.X != 0.0f)
	{
		ControlledPawn->AddControllerYawInput(Value.X);
	}

	if (Value.Y != 0.0f)
	{
		ControlledPawn->AddControllerPitchInput(Value.Y);
	}
}

AArenaPlayerState* AArenaPlayerController::GetArenaPlayerState() const
{
	return CastChecked<AArenaPlayerState>(PlayerState, ECastCheckedType::NullAllowed);
}

UArenaAbilitySystemComponent* AArenaPlayerController::GetArenaAbilitySystemComponent() const
{
	const AArenaPlayerState* ArenaPS = GetArenaPlayerState();
	return ArenaPS ? ArenaPS->GetArenaAbilitySystemComponent() : nullptr;
}

void AArenaPlayerController::SetGenericTeamId(const FGenericTeamId& TeamID)
{
	UE_LOG(LogArenaTeams, Error, TEXT("You can't set the team ID on a player controller (%s); it's driven by the associated player state"), *GetPathNameSafe(this));
}

FGenericTeamId AArenaPlayerController::GetGenericTeamId() const
{
	if (const IArenaTeamAgentInterface* PSWithTeamInterface = Cast<IArenaTeamAgentInterface>(PlayerState))
	{
		return PSWithTeamInterface->GetGenericTeamId();
	}
	return FGenericTeamId::NoTeam;
}

FOnArenaTeamIndexChangedDelegate* AArenaPlayerController::GetOnTeamIndexChangedDelegate()
{
	return &OnTeamChangedDelegate;
}

void AArenaPlayerController::PreInitializeComponents()
{
	Super::PreInitializeComponents();
}

void AArenaPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (AArenaCharacter* ArenaPawn = GetPawn<AArenaCharacter>())
	{
		InventoryManagerComponent->InitializeForPawn(ArenaPawn);
	}
}

void AArenaPlayerController::OnUnPossess()
{
	// Item grants must be revoked while both the old pawn and its ASC are still bound.
	if (AArenaCharacter* ArenaPawn = GetPawn<AArenaCharacter>())
	{
		InventoryManagerComponent->ReleasePawn(ArenaPawn);
	}
	Super::OnUnPossess();
}

void AArenaPlayerController::InitPlayerState()
{
	Super::InitPlayerState();
	BroadcastOnPlayerStateChanged();
}

void AArenaPlayerController::CleanupPlayerState()
{
	Super::CleanupPlayerState();
	BroadcastOnPlayerStateChanged();
}

void AArenaPlayerController::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	BroadcastOnPlayerStateChanged();
}

void AArenaPlayerController::OnCameraPenetratingTarget()
{
	bHideViewTargetPawnNextFrame = true;
}

void AArenaPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (const UArenaLocalPlayer* LocalPlayer = Cast<UArenaLocalPlayer>(GetLocalPlayer()))
	{
		bForceFeedbackEnabled = LocalPlayer->GetSharedSettings()->GetForceFeedbackEnabled();
	}

	check(DefaultMappingContext);

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Subsystem->AddMappingContext(DefaultMappingContext, 0);
		
		if (UEnhancedInputUserSettings* UserSettings =  Subsystem->GetUserSettings())
		{
			UserSettings->RegisterInputMappingContext(DefaultMappingContext);
		}
 
	}
}

void AArenaPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
}

void AArenaPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	
	DOREPLIFETIME(AArenaPlayerController, InventoryManagerComponent);
}

void AArenaPlayerController::PreProcessInput(const float DeltaTime, const bool bGamePaused)
{
	Super::PreProcessInput(DeltaTime, bGamePaused);
}

void AArenaPlayerController::PostProcessInput(const float DeltaTime, const bool bGamePaused)
{
	if (UArenaAbilitySystemComponent* ArenaASC = GetArenaAbilitySystemComponent())
	{
		ArenaASC->ProcessAbilityInput(DeltaTime, bGamePaused, IsRoomChatOpen());
	}
	
	Super::PostProcessInput(DeltaTime, bGamePaused);
}

void AArenaPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
}

void AArenaPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
}

void AArenaPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UArenaInputComponent* ArenaIC = CastChecked<UArenaInputComponent>(InputComponent);
	check(ArenaIC);

	if (ensureMsgf(ArenaIC, TEXT("Unexpected Input Component class! The Gameplay Abilities will not be bound to their inputs. Change the input component to UArenaInputComponent or a subclass of it.")))
	{
		ArenaIC->BindAbilityActions(InputConfig, this, &ThisClass::Input_AbilityInputTagPressed, &ThisClass::Input_AbilityInputTagReleased);

		ArenaIC->BindNativeAction(InputConfig, ArenaGameplayTags::InputTag_Move, ETriggerEvent::Triggered, this, &ThisClass::Input_Move, /*bLogIfNotFound=*/ false);
		ArenaIC->BindNativeAction(InputConfig, ArenaGameplayTags::InputTag_LookMouse, ETriggerEvent::Triggered, this, &ThisClass::Input_LookMouse, /*bLogIfNotFound=*/ false);
		ArenaIC->BindNativeAction(InputConfig, ArenaGameplayTags::InputTag_LookGamepad, ETriggerEvent::Triggered, this, &ThisClass::Input_LookGamepad, /*bLogIfNotFound=*/ false);
	}
}

void AArenaPlayerController::OnPlayerStateChangedTeam(UObject* TeamAgent, int32 OldTeam, int32 NewTeam)
{
	ConditionalBroadcastTeamChanged(this, IntegerToGenericTeamId(OldTeam), IntegerToGenericTeamId(NewTeam));
}

void AArenaPlayerController::BroadcastOnPlayerStateChanged()
{
	// Unbind from the old player state, if any
	FGenericTeamId OldTeamID = FGenericTeamId::NoTeam;
	if (LastSeenPlayerState != nullptr)
	{
		if (IArenaTeamAgentInterface* PlayerStateTeamInterface = Cast<IArenaTeamAgentInterface>(LastSeenPlayerState))
		{
			OldTeamID = PlayerStateTeamInterface->GetGenericTeamId();
			PlayerStateTeamInterface->GetTeamChangedDelegateChecked().RemoveAll(this);
		}
	}

	// Bind to the new player state, if any
	FGenericTeamId NewTeamID = FGenericTeamId::NoTeam;
	if (PlayerState != nullptr)
	{
		if (IArenaTeamAgentInterface* PlayerStateTeamInterface = Cast<IArenaTeamAgentInterface>(PlayerState))
		{
			NewTeamID = PlayerStateTeamInterface->GetGenericTeamId();
			PlayerStateTeamInterface->GetTeamChangedDelegateChecked().AddDynamic(this, &ThisClass::OnPlayerStateChangedTeam);
		}
	}

	// Broadcast the team change (if it really has)
	ConditionalBroadcastTeamChanged(this, OldTeamID, NewTeamID);

	LastSeenPlayerState = PlayerState;
}
