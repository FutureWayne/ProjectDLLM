// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Engine/DataAsset.h"
#include "ArenaProgressionDefinition.generated.h"

class UArenaDeploymentDefinitionData;
class UArenaGrenadeDefinitionData;
class UArenaGroundAreaDefinition;
class UArenaInventoryItemDefinition;
struct FArenaStartingLoadout;
struct FGameplayTag;

UENUM(BlueprintType)
enum class EArenaTalentSlot : uint8
{
	Primary,
	Secondary,
	Mobility,
	Deployment
};

/** Mobility and deployment upgrades affect the next cast. Zero disables an effect. */
UENUM(BlueprintType)
enum class EArenaTalentModifier : uint8
{
	RefreshPrimary,
	KickSpeedCmPerSec,
	WallJumpSpeedCmPerSec,
	ReturnWindowSeconds,
	AmbushRadiusCm,
	AimAtTarget,
	ReturnAfterDrops,
	FollowCaster,
	RepelSpeedCmPerSec
};

UENUM()
enum class EArenaPurchaseResult : uint8
{
	Available,
	Purchased,
	Unknown,
	Owned,
	Excluded,
	Prerequisite,
	Insufficient,
	Locked,
	Stale,
	Busy,
	InvalidLoadout
};

USTRUCT(BlueprintType)
struct ARENA_API FArenaTalentNode
{
	GENERATED_BODY()

	/** Stable network identifier. The screen binds to the matching Node_<Id> widget. */
	UPROPERTY(EditAnywhere, Category = "Node")
	FName Id;

	UPROPERTY(EditAnywhere, Category = "Node")
	EArenaTalentSlot Slot = EArenaTalentSlot::Primary;

	UPROPERTY(EditAnywhere, Category = "Node")
	FText Title;

	/** Optional {Key} is formatted with the local binding for this slot in the menu and confirmation. */
	UPROPERTY(EditAnywhere, Category = "Node", meta = (MultiLine = "true"))
	FText Description;

	UPROPERTY(EditAnywhere, Category = "Rules", meta = (ClampMin = "1"))
	int32 Cost = 2;

	/** Within a slot the first non-empty route locks out every other route. Leave empty for shared finishers. */
	UPROPERTY(EditAnywhere, Category = "Rules")
	FName Route;

	/** Nodes in the same choice group are mutually exclusive within this slot. */
	UPROPERTY(EditAnywhere, Category = "Rules")
	FName ChoiceGroup;

	UPROPERTY(EditAnywhere, Category = "Rules")
	TArray<FName> RequiresAny;

	/** Unlock a mobility or deployment item. Its fragments own both the ability set and deployment data. */
	UPROPERTY(EditAnywhere, Category = "Equipment", meta = (EditCondition = "Slot == EArenaTalentSlot::Mobility || Slot == EArenaTalentSlot::Deployment", EditConditionHides))
	TSubclassOf<UArenaInventoryItemDefinition> Item;

	/** Complete projectile definition for an ordinary grenade upgrade. */
	UPROPERTY(EditAnywhere, Category = "Grenade", meta = (EditCondition = "Slot == EArenaTalentSlot::Primary || Slot == EArenaTalentSlot::Secondary", EditConditionHides))
	TObjectPtr<UArenaGrenadeDefinitionData> GrenadeOverride;

	/** Shared finishers select a complete definition using the one purchased prerequisite in RequiresAny. */
	UPROPERTY(EditAnywhere, Category = "Grenade", meta = (EditCondition = "Slot == EArenaTalentSlot::Primary || Slot == EArenaTalentSlot::Secondary", EditConditionHides))
	TMap<FName, TObjectPtr<UArenaGrenadeDefinitionData>> GrenadeVariants;

	UPROPERTY(EditAnywhere, Category = "Effects", meta = (EditCondition = "Slot == EArenaTalentSlot::Mobility || Slot == EArenaTalentSlot::Deployment", EditConditionHides))
	TMap<EArenaTalentModifier, float> Modifiers;

	UPROPERTY(EditAnywhere, Category = "Effects", meta = (EditCondition = "Slot == EArenaTalentSlot::Deployment", EditConditionHides))
	TObjectPtr<UArenaGroundAreaDefinition> GroundArea;
};

/** Transient read-only resolution of a single player's choices. Referenced assets belong to the tree or its item fragments. */
struct ARENA_API FArenaTalentBuild
{
	TMap<EArenaTalentModifier, float> Modifiers;
	const UArenaGrenadeDefinitionData* Grenade = nullptr;
	const UArenaDeploymentDefinitionData* Deployment = nullptr;
	const UArenaGroundAreaDefinition* GroundArea = nullptr;
	TSubclassOf<UArenaInventoryItemDefinition> Item;

	float Value(EArenaTalentModifier Key) const { return Modifiers.FindRef(Key); }
	bool Has(EArenaTalentModifier Key) const { return Value(Key) > 0.0f; }
};

/** Shared, immutable content selected by the player progression component. */
UCLASS(BlueprintType)
class ARENA_API UArenaProgressionDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Match", meta = (ClampMin = "0"))
	int32 KillAward = 2;

	UPROPERTY(EditAnywhere, Category = "Match", meta = (ClampMin = "0"))
	int32 DeathAward = 1;

	UPROPERTY(EditAnywhere, Category = "Talents", meta = (TitleProperty = "{Id} - {Title}"))
	TArray<FArenaTalentNode> Nodes;

	const FArenaTalentNode* FindNode(FName Id) const;
	EArenaPurchaseResult Evaluate(FName Id, const TArray<FName>& Owned, int32 Balance, FName* OutConflict = nullptr) const;
	static FGameplayTag GetSlotTag(EArenaTalentSlot Slot);
	FArenaTalentBuild Resolve(EArenaTalentSlot Slot, const TArray<FName>& Owned, const FArenaStartingLoadout& Base) const;
	bool SupportsLoadout(const FArenaStartingLoadout& Base) const;
	/** Full rules and item validation for immutable content. Presentation is checked separately in the editor. */
	bool IsConfigured() const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
