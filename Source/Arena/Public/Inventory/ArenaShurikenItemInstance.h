// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Inventory/ArenaInventoryItemInstance.h"
#include "ArenaShurikenItemInstance.generated.h"

class AArenaCharacter;
class AArenaReturningShuriken;

UENUM()
enum class EArenaBladeAction : uint8
{
	Throw,
	Recall,
	Bonus,
	Wait
};

/** Sent with a primary press. Actor references may still be unmapped on the owner. */
USTRUCT()
struct ARENA_API FArenaBladeCommand
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 Volley = 0;

	/** A later shot can make Recall available again within the same burst. */
	UPROPERTY()
	uint32 Revision = 0;

	UPROPERTY()
	EArenaBladeAction Action = EArenaBladeAction::Throw;

	bool operator==(const FArenaBladeCommand& Other) const
	{
		return Volley == Other.Volley && Revision == Other.Revision && Action == Other.Action;
	}
};

/** The primary inventory source owns one volley across separate GAS activations. */
UCLASS()
class ARENA_API UArenaShurikenItemInstance : public UArenaInventoryItemInstance
{
	GENERATED_BODY()

public:
	static UArenaShurikenItemInstance* Find(const APawn* Pawn);

	FArenaBladeCommand GetCommand() const { return Command; }
	AArenaReturningShuriken* GetActiveShuriken() const;
	bool BeginBladeVolley();
	void TrackShuriken(AArenaReturningShuriken* Blade);
	void ReleaseShuriken(AArenaReturningShuriken* Blade, bool bCaught);
	void RecallVolley();
	void ConsumeBonus();

private:
	virtual void OnGranted(APawn* Pawn) override;
	virtual void OnRemoved() override;
	virtual void OnConfigurationReset() override;

	void ClearVolley();
	void RefreshCommand();

	UFUNCTION()
	void OnRep_Command();

	UPROPERTY(ReplicatedUsing = OnRep_Command)
	FArenaBladeCommand Command;

	UPROPERTY(Replicated)
	TArray<TObjectPtr<AArenaReturningShuriken>> Blades;

	/** Server only. Never resolve an old flight against the controller's next pawn. */
	TWeakObjectPtr<AArenaCharacter> GrantedCharacter;
	bool bBonusGranted = false;
	bool bBonusReady = false;
};
