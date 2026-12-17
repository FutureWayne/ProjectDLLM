// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Input/CommonBoundActionButton.h"
#include "ArenaBoundActionButton.generated.h"

/**
 * Arena extension of UCommonBoundActionButton that exposes destructive-action semantic metadata
 * (such as leaving a lobby) to Widget Blueprints without placing any styling or color logic in C++.
 * Non-destructive actions keep the exact default W_BoundActionButton visual behavior.
 */
UCLASS(Abstract, BlueprintType, Blueprintable, meta = (DisableNativeTick))
class ARENA_API UArenaBoundActionButton : public UCommonBoundActionButton
{
	GENERATED_BODY()

public:
	UArenaBoundActionButton(const FObjectInitializer& ObjectInitializer);

	//~ Begin ICommonBoundActionButtonInterface
	virtual void SetRepresentedAction(FUIActionBindingHandle InBindingHandle) override;
	//~ End ICommonBoundActionButtonInterface

	UFUNCTION(BlueprintCallable, Category = "Arena|UI")
	void SetIsDestructive(bool bInIsDestructive);

	UFUNCTION(BlueprintPure, Category = "Arena|UI")
	bool GetIsDestructive() const
	{
		return bIsDestructive;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|UI")
	FName GetRepresentedActionName() const
	{
		return RepresentedActionName;
	}

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeOnCurrentTextStyleChanged() override;
	virtual void UpdateInputActionWidget() override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|UI")
	void BP_OnDestructiveStateChanged(bool bInIsDestructive);

	/** Action row names (from CommonUI action DataTables) automatically treated as destructive. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|UI")
	TArray<FName> DestructiveActionNames;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Arena|UI")
	FName RepresentedActionName = NAME_None;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Arena|UI")
	bool bIsDestructive = false;
};
