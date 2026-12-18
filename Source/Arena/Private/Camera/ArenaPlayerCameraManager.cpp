// Copyright Ludens Studio. All Rights Reserved.

#include "Camera/ArenaPlayerCameraManager.h"

#include "Async/TaskGraphInterfaces.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/Pawn.h"
#include "Character/ArenaHealthComponent.h"
#include "Character/ArenaCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/ArenaCameraComponent.h"
#include "Camera/CameraLensEffectInterface.h"
#include "Camera/ArenaUICameraManagerComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaPlayerCameraManager)

class FDebugDisplayInfo;

static FName UICameraComponentName(TEXT("UICamera"));

AArenaPlayerCameraManager::AArenaPlayerCameraManager(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultFOV = ARENA_CAMERA_DEFAULT_FOV;
	ViewPitchMin = ARENA_CAMERA_DEFAULT_PITCH_MIN;
	ViewPitchMax = ARENA_CAMERA_DEFAULT_PITCH_MAX;

	UICamera = CreateDefaultSubobject<UArenaUICameraManagerComponent>(UICameraComponentName);
}

UArenaUICameraManagerComponent* AArenaPlayerCameraManager::GetUICameraComponent() const
{
	return UICamera;
}

void AArenaPlayerCameraManager::UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	if (bKillCameraActive)
	{
		APawn* CurrentPawn = PCOwner ? PCOwner->GetPawn() : nullptr;
		const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(CurrentPawn);
		if (CurrentPawn && CurrentPawn != KillCameraVictim.Get() && (!Health || !Health->IsDeadOrDying()))
		{
			StopKillCamera();
		}
	}

	// If the UI Camera is looking at something, let it have priority.
	if (UICamera->NeedsToUpdateViewTarget())
	{
		Super::UpdateViewTarget(OutVT, DeltaTime);
		UICamera->UpdateViewTarget(OutVT, DeltaTime);
		return;
	}

	if (bKillCameraActive)
	{
		if (APawn* Victim = KillCameraVictim.Get())
		{
			// The authority view target can remain the killer for network relevancy.
			// Evaluate the victim's original camera so its FOV blend and modifiers keep running.
			FTViewTarget VictimViewTarget = OutVT;
			VictimViewTarget.Target = Victim;
			Super::UpdateViewTarget(VictimViewTarget, DeltaTime);
			LastVictimCameraView = VictimViewTarget.POV;
		}
		OutVT.POV = LastVictimCameraView;
		UpdateKillCamera(OutVT, DeltaTime);
		return;
	}

	Super::UpdateViewTarget(OutVT, DeltaTime);
}

void AArenaPlayerCameraManager::DisplayDebug(UCanvas* Canvas, const FDebugDisplayInfo& DebugDisplay, float& YL, float& YPos)
{
	check(Canvas);

	FDisplayDebugManager& DisplayDebugManager = Canvas->DisplayDebugManager;

	DisplayDebugManager.SetFont(GEngine->GetSmallFont());
	DisplayDebugManager.SetDrawColor(FColor::Yellow);
	DisplayDebugManager.DrawString(FString::Printf(TEXT("ArenaPlayerCameraManager: %s"), *GetNameSafe(this)));

	Super::DisplayDebug(Canvas, DebugDisplay, YL, YPos);

	const APawn* Pawn = (PCOwner ? PCOwner->GetPawn() : nullptr);

	if (const UArenaCameraComponent* CameraComponent = UArenaCameraComponent::FindCameraComponent(Pawn))
	{
		CameraComponent->DrawDebug(Canvas);
	}
}


void AArenaPlayerCameraManager::StartKillCamera(APawn* Victim, APawn* Killer)
{
	StopKillCamera();
	// Suicide and environmental deaths retain the existing death camera and disappearance sequence.
	if (!IsValid(Victim) || !IsValid(Killer) || Killer == Victim || !PCOwner || !PCOwner->IsLocalController())
	{
		return;
	}

	KillCameraVictim = Victim;
	KillCameraKiller = Killer;
	LastVictimCameraView = GetCameraCacheView();
	KillCameraAnchorLocation = LastVictimCameraView.Location + KillCameraAnchorOffset;
	LastKillCameraRotation = LastVictimCameraView.Rotation;
	KillCameraBlendElapsed = 0.0f;
	bKillCameraActive = true;
	UpdateKillCameraHighlight(Killer, true);
}

void AArenaPlayerCameraManager::StopKillCamera()
{
	if (bKillCameraActive && KillCameraKiller.IsValid())
	{
		UpdateKillCameraHighlight(KillCameraKiller.Get(), false);
	}
	bKillCameraActive = false;
	KillCameraVictim.Reset();
	KillCameraKiller.Reset();
}

void AArenaPlayerCameraManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopKillCamera();
	Super::EndPlay(EndPlayReason);
}

void AArenaPlayerCameraManager::UpdateKillCamera(FTViewTarget& OutVT, float DeltaTime)
{
	OutVT.POV.Location = KillCameraAnchorLocation;

	if (APawn* Killer = KillCameraKiller.Get())
	{
		FVector AimLocation = Killer->GetActorLocation();
		if (AArenaCharacter* KillerCharacter = Cast<AArenaCharacter>(Killer))
		{
			if (const USkeletalMeshComponent* DisplayMesh = KillerCharacter->GetDisplayMesh())
			{
				AimLocation = DisplayMesh->Bounds.Origin;
			}
		}
		const FVector LookDirection = AimLocation - OutVT.POV.Location;
		if (!LookDirection.IsNearlyZero())
		{
			FRotator DesiredRotation = LookDirection.Rotation();
			DesiredRotation.Roll = LastVictimCameraView.Rotation.Roll;
			const float Duration = FMath::Max(KillCameraBlendDuration, 0.01f);
			if (KillCameraBlendElapsed < Duration)
			{
				// Spend the remaining turn from the current view so a target crossing behind us
				// cannot switch the initial shortest arc halfway through the blend.
				const float PreviousWeight = FMath::SmoothStep(0.0f, Duration, KillCameraBlendElapsed);
				KillCameraBlendElapsed = FMath::Min(KillCameraBlendElapsed + FMath::Max(DeltaTime, 0.0f), Duration);
				const float Weight = FMath::SmoothStep(0.0f, Duration, KillCameraBlendElapsed);
				const float Step = PreviousWeight < 1.0f ? (Weight - PreviousWeight) / (1.0f - PreviousWeight) : 1.0f;
				LastKillCameraRotation = FQuat::Slerp(LastKillCameraRotation.Quaternion(),
					DesiredRotation.Quaternion(), Step).Rotator();
			}
			else
			{
				LastKillCameraRotation = FMath::RInterpTo(LastKillCameraRotation, DesiredRotation,
					DeltaTime, KillCameraFollowSmoothingSpeed);
			}
		}
		// Camera updates run after pawn ticks, so the normal team stencil cannot erase this highlight.
		UpdateKillCameraHighlight(Killer, true);
	}
	else if (IsValid(OutVT.Target))
	{
		// The engine assigns lens ownership at spawn. Keep the same instances on the fallback view target.
		for (const TScriptInterface<ICameraLensEffectInterface>& Effect : CameraLensEffects)
		{
			AActor* LensActor = Cast<AActor>(Effect.GetObject());
			if (IsValid(LensActor) && LensActor->GetOwner() != OutVT.Target)
			{
				LensActor->SetOwner(OutVT.Target);
			}
		}
	}

	// Never feed the look-at rotation back into the victim's control rotation or orbit position.
	OutVT.POV.Rotation = LastKillCameraRotation;
	OutVT.POV.PostProcessSettings = KillCameraPostProcessSettings;
	OutVT.POV.PostProcessBlendWeight = 1.0f;
}
