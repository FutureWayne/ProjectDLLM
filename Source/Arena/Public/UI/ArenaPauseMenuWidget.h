// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "UI/ArenaActivatableWidget.h"

#include "ArenaPauseMenuWidget.generated.h"

class UArenaMenuNavButton;
class UCommonActivatableWidget;
class UWidget;
class UWorld;

/**
 * In-game ESC pause menu controller.
 * Owns button bindings, focus restoration, confirmation prompts, session cleanup and navigation;
 * layout, materials, colors and animations live in the Widget Blueprint.
 */
UCLASS(Abstract, BlueprintType, Blueprintable)
class ARENA_API UArenaPauseMenuWidget : public UArenaActivatableWidget
{
	GENERATED_BODY()

public:
	UArenaPauseMenuWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "Arena|PauseMenu")
	void RequestResume();

	UFUNCTION(BlueprintCallable, Category = "Arena|PauseMenu")
	void RequestOpenSettings();

	const TSoftClassPtr<UCommonActivatableWidget>& GetSettingsScreenClass() const { return SettingsScreenClass; }

	UFUNCTION(BlueprintCallable, Category = "Arena|PauseMenu")
	void RequestLeaveMatch();

	UFUNCTION(BlueprintCallable, Category = "Arena|PauseMenu")
	void RequestQuitGame();

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeOnActivated() override;
	virtual void NativeDestruct() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UArenaMenuNavButton> ResumeButton;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UArenaMenuNavButton> SettingsButton;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UArenaMenuNavButton> LeaveMatchButton;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UArenaMenuNavButton> QuitGameButton;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|PauseMenu")
	TSoftClassPtr<UCommonActivatableWidget> SettingsScreenClass;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|PauseMenu")
	TSoftObjectPtr<UWorld> FrontEndMapReference;

private:
	void ApplyButtonMetadata();
	void CleanUpActiveSessions() const;

	TWeakObjectPtr<UWidget> LastFocusedNavWidget;
};
