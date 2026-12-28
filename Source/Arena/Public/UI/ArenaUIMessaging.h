// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Messaging/CommonMessagingSubsystem.h"
#include "Templates/SubclassOf.h"
#include "UObject/SoftObjectPtr.h"

#include "ArenaUIMessaging.generated.h"

class FSubsystemCollectionBase;
class UCommonGameDialog;
class UCommonGameDialogDescriptor;
class UObject;
class UUserWidget;

/**
 * 
 */
UCLASS()
class ARENA_API UArenaUIMessaging : public UCommonMessagingSubsystem
{
	GENERATED_BODY()

public:
	UArenaUIMessaging() { }

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** A warmup cue can outlive its target when play begins and the server replaces the pawns. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Messages")
	static void ExpireAtPlayPhase(UUserWidget* Message);

	virtual void ShowConfirmation(UCommonGameDialogDescriptor* DialogDescriptor, FCommonMessagingResultDelegate ResultCallback = FCommonMessagingResultDelegate()) override;
	/** Lets a transient screen dismiss only its own dialog when its gameplay context expires. */
	UCommonGameDialog* ShowTrackedConfirmation(UCommonGameDialogDescriptor* DialogDescriptor, FCommonMessagingResultDelegate ResultCallback);

	virtual void ShowError(UCommonGameDialogDescriptor* DialogDescriptor, FCommonMessagingResultDelegate ResultCallback = FCommonMessagingResultDelegate()) override;

private:
	UPROPERTY()
	TSubclassOf<UCommonGameDialog> ConfirmationDialogClassPtr;

	UPROPERTY()
	TSubclassOf<UCommonGameDialog> ErrorDialogClassPtr;

	UPROPERTY(config)
	TSoftClassPtr<UCommonGameDialog> ConfirmationDialogClass;

	UPROPERTY(config)
	TSoftClassPtr<UCommonGameDialog> ErrorDialogClass;
};
