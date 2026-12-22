// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Engine/DataTable.h"
#include "UI/ArenaActivatableWidget.h"
#include "ArenaCreditsWidget.generated.h"

class UScrollBox;

/** Optional text fields are displayed in order. Start a new group by filling in Section. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaCreditRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Credits")
	int32 SortOrder = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Credits")
	FText Section;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Credits")
	FText Role;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Credits")
	FText Attribution;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Credits")
	FText Details;
};

/** One playback session. The viewport supplies the current end position in Slate units. */
struct ARENA_API FArenaCreditsPlayback
{
	void Start(float StartHoldSeconds);
	void Browse(float Delta, float EndPosition);
	bool Advance(float DeltaSeconds, float EndPosition, float Speed, float EndHoldSeconds);

	float Position = 0.0f;
	bool bPaused = false;

private:
	float StartRemaining = 0.0f;
	float TimeAtEnd = 0.0f;
};

UCLASS(Abstract, Blueprintable)
class ARENA_API UArenaCreditsWidget : public UArenaActivatableWidget
{
	GENERATED_BODY()

public:
	UArenaCreditsWidget(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnActivated() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Credits")
	void BP_ResetCredits();

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Credits")
	void BP_AddCredit(const FText& Section, const FText& Role, const FText& Attribution, const FText& Details);

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Credits")
	void BP_OnPositionChanged(float Position);

private:
	void PopulateCredits();
	void TogglePlayback();
	void Browse(float Direction);
	void RefreshPlaybackAction();

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Credits", meta = (RequiredAssetDataTags = "RowStructure=/Script/Arena.ArenaCreditRow"))
	TObjectPtr<UDataTable> CreditsTable;

	/** Slate units per second. */
	UPROPERTY(EditDefaultsOnly, Category = "Arena|Credits", meta = (ClampMin = "1.0"))
	float ScrollSpeed = 42.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Credits", meta = (ClampMin = "0.0", Units = "s"))
	float StartHoldSeconds = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Credits", meta = (ClampMin = "0.0", Units = "s"))
	float EndHoldSeconds = 3.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Credits", meta = (ClampMin = "1.0"))
	float BrowseStep = 72.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Credits", meta = (RowType = "/Script/CommonUI.CommonInputActionDataBase"))
	FDataTableRowHandle PlaybackAction;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Credits", meta = (RowType = "/Script/CommonUI.CommonInputActionDataBase"))
	FDataTableRowHandle UpAction;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Credits", meta = (RowType = "/Script/CommonUI.CommonInputActionDataBase"))
	FDataTableRowHandle DownAction;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Credits", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UScrollBox> CreditsScroll;

	FArenaCreditsPlayback Playback;
	FUIActionBindingHandle PlaybackHandle;
};
