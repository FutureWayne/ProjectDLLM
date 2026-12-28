// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaUIManagerSubsystem.h"

#include "CommonLocalPlayer.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameState/ArenaGameState.h"
#include "GameUIPolicy.h"
#include "PrimaryGameLayout.h"
#include "UI/HUD/ArenaHUD.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaUIManagerSubsystem)

class FSubsystemCollectionBase;

UArenaUIManagerSubsystem::UArenaUIManagerSubsystem()
{
}

void UArenaUIManagerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UArenaUIManagerSubsystem::Tick), 0.0f);
}

void UArenaUIManagerSubsystem::Deinitialize()
{
	Super::Deinitialize();

	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
}

bool UArenaUIManagerSubsystem::Tick(float DeltaTime)
{
	SyncRootLayoutVisibilityToShowHUD();
	
	return true;
}

void UArenaUIManagerSubsystem::SyncRootLayoutVisibilityToShowHUD()
{
	const AArenaGameState* GameState = GetWorld() ? GetWorld()->GetGameState<AArenaGameState>() : nullptr;
	const bool bFinaleActive = GameState && (GameState->GetMatchFinaleData().bActive || GameState->GetMatchFinaleStage() != EArenaMatchFinaleStage::None);

	if (const UGameUIPolicy* Policy = GetCurrentUIPolicy())
	{
		for (ULocalPlayer* LocalPlayer : GetGameInstance()->GetLocalPlayers())
		{
			bool bShouldShowUI = true;
			
			if (const APlayerController* PC = LocalPlayer->GetPlayerController(GetWorld()))
			{
				const AHUD* HUD = PC->GetHUD();
				if (const auto* ArenaHUD = Cast<AArenaHUD>(HUD))
				{
					// The hint is added directly to the player viewport, outside the root layout.
					ArenaHUD->SyncCombatHintVisibility();
				}

				// The finale hides the gameplay layer separately; menu and modal layers still need the root layout.
				if (HUD && !HUD->bShowHUD && !bFinaleActive)
				{
					bShouldShowUI = false;
				}
			}

			if (UPrimaryGameLayout* RootLayout = Policy->GetRootLayout(CastChecked<UCommonLocalPlayer>(LocalPlayer)))
			{
				const ESlateVisibility DesiredVisibility = bShouldShowUI ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed;
				
				if (DesiredVisibility != RootLayout->GetVisibility())
				{
					RootLayout->SetVisibility(DesiredVisibility);	
				}
			}
		}
	}
}
