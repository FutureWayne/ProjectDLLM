// Copyright Ludens Studio. All Rights Reserved.

#include "UI/Widget/ArenaPerformanceReadout.h"

#include "DynamicRHI.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameState/ArenaGameState.h"
#include "Misc/App.h"
#include "RenderTimer.h"
#include "Settings/ArenaSettingsLocal.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaPerformanceReadout)

#define LOCTEXT_NAMESPACE "ArenaPerformanceReadout"

namespace
{
	constexpr float SampleInterval = 0.25f;
	constexpr int32 SampleCount = 12;

	TOptional<float> ReadMilliseconds(uint32 Cycles)
	{
		if (Cycles > 0)
		{
			return FPlatformTime::ToMilliseconds(Cycles);
		}
		return {};
	}
}

void UArenaPerformanceReadout::NativeConstruct()
{
	Super::NativeConstruct();

	if (UArenaSettingsLocal* LocalSettings = UArenaSettingsLocal::Get())
	{
		Settings = LocalSettings;
		LocalSettings->OnPerfStatDisplayStateChanged().AddUObject(this, &ThisClass::RefreshMode);
		RefreshMode();
	}
}

void UArenaPerformanceReadout::NativeDestruct()
{
	if (Settings.IsValid())
	{
		Settings->OnPerfStatDisplayStateChanged().RemoveAll(this);
	}
	Settings.Reset();
	StopSampling();
	Super::NativeDestruct();
}

void UArenaPerformanceReadout::StopSampling()
{
	FTSTicker::GetCoreTicker().RemoveTicker(SampleHandle);
	SampleHandle.Reset();
	History.Reset();
}

void UArenaPerformanceReadout::RefreshMode()
{
	using EMode = EArenaStatDisplayMode;
	DisplayMode = Settings.IsValid() ? Settings->GetPerfStatDisplayState(Stat) : EMode::Hidden;
	const bool bEnabled = DisplayMode != EMode::Hidden;
	OnDisplayModeChanged(bEnabled, DisplayMode == EMode::TextOnly || DisplayMode == EMode::TextAndGraph,
		DisplayMode == EMode::GraphOnly || DisplayMode == EMode::TextAndGraph, Caption);

	if (!bEnabled)
	{
		StopSampling();
	}
	else if (!SampleHandle.IsValid())
	{
		Sample(0.0f);
		SampleHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::Sample), SampleInterval);
	}
}

float UArenaPerformanceReadout::GetRecentSample(int32 SamplesAgo) const
{
	return History.IsEmpty() ? 0.0f : History[FMath::Clamp(SamplesAgo, 0, History.Num() - 1)];
}

bool UArenaPerformanceReadout::Sample(float DeltaTime)
{
	const TOptional<float> Value = ReadMetric();
	if (!Value.IsSet())
	{
		History.Reset();
		OnSampleChanged(LOCTEXT("Unavailable", "N/A"), false);
		return true;
	}

	if (History.Num() == SampleCount)
	{
		History.Pop(EAllowShrinking::No);
	}
	History.Insert(Value.GetValue(), 0);
	FNumberFormattingOptions Format;
	Format.SetMaximumFractionalDigits(1);
	Format.SetUseGrouping(false);
	OnSampleChanged(FText::AsNumber(Value.GetValue(), &Format), true);
	return true;
}

TOptional<float> UArenaPerformanceReadout::ReadMetric() const
{
	using EStat = EArenaDisplayablePerformanceStat;
	switch (Stat)
	{
	case EStat::ClientFPS:
		if (FApp::GetDeltaTime() > 0.0)
		{
			return static_cast<float>(1.0 / FApp::GetDeltaTime());
		}
		return {};
	case EStat::ServerFPS:
		if (const AArenaGameState* State = GetWorld() ? GetWorld()->GetGameState<AArenaGameState>() : nullptr)
		{
			if (State->GetServerFrameRate() != 0)
			{
				return static_cast<float>(State->GetServerFrameRate());
			}
		}
		return {};
	case EStat::IdleTime:
		return static_cast<float>(FApp::GetIdleTime() * 1000.0);
	case EStat::FrameTime:
		return static_cast<float>(FApp::GetDeltaTime() * 1000.0);
	case EStat::FrameTime_GameThread:
		return ReadMilliseconds(GGameThreadTime);
	case EStat::FrameTime_RenderThread:
		return ReadMilliseconds(GRenderThreadTime);
	case EStat::FrameTime_RHIThread:
		return ReadMilliseconds(GRHIThreadTime);
	case EStat::FrameTime_GPU:
		return GDynamicRHI ? ReadMilliseconds(RHIGetGPUFrameCycles()) : TOptional<float>();
	default:
		break;
	}

	const APlayerController* Controller = GetOwningPlayer();
	const UNetConnection* Connection = Controller ? Controller->GetNetConnection() : nullptr;
	if (!Connection)
	{
		return {};
	}

	switch (Stat)
	{
	case EStat::Ping:
		if (const APlayerState* State = Controller->GetPlayerState<APlayerState>())
		{
			return State->GetPingInMilliseconds();
		}
		break;
	case EStat::PacketLoss_Incoming:
		return Connection->GetInLossPercentage().GetAvgLossPercentage() * 100.0f;
	case EStat::PacketLoss_Outgoing:
		return Connection->GetOutLossPercentage().GetAvgLossPercentage() * 100.0f;
	case EStat::PacketRate_Incoming:
		return static_cast<float>(Connection->InPacketsPerSecond);
	case EStat::PacketRate_Outgoing:
		return static_cast<float>(Connection->OutPacketsPerSecond);
	case EStat::PacketSize_Incoming:
		if (Connection->InPacketsPerSecond > 0)
		{
			return static_cast<float>(Connection->InBytesPerSecond) / Connection->InPacketsPerSecond;
		}
		break;
	case EStat::PacketSize_Outgoing:
		if (Connection->OutPacketsPerSecond > 0)
		{
			return static_cast<float>(Connection->OutBytesPerSecond) / Connection->OutPacketsPerSecond;
		}
		break;
	default:
		break;
	}

	return {};
}

#undef LOCTEXT_NAMESPACE
