// Copyright Ludens Studio. All Rights Reserved.

#include "Player/ArenaProgressionDefinition.h"

#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Inventory/ArenaItemGrant.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace
{
	bool HasValidSkillNode(const FArenaTalentNode& Node)
	{
		if ((Node.Slot != EArenaTalentSlot::Mobility && Node.Slot != EArenaTalentSlot::Deployment) ||
			Node.GrenadeOverride || !Node.GrenadeVariants.IsEmpty() || (Node.GroundArea && Node.Slot != EArenaTalentSlot::Deployment) ||
			(Node.Item.Get() != nullptr) != Node.RequiresAny.IsEmpty())
		{
			return false;
		}
		for (const TPair<EArenaTalentModifier, float>& Modifier : Node.Modifiers)
		{
			if (!FMath::IsFinite(Modifier.Value) || Modifier.Value < 0.0f ||
				(Modifier.Key == EArenaTalentModifier::ReturnAfterDrops && Modifier.Value >= static_cast<float>(MAX_int32)))
			{
				return false;
			}
		}
		return true;
	}

	const UArenaGrenadeDefinitionData* GrenadeForNode(const FArenaTalentNode& Node, FName Parent)
	{
		if (Node.Item || Node.GroundArea || !Node.Modifiers.IsEmpty())
		{
			return nullptr;
		}
		if (Node.RequiresAny.Num() <= 1)
		{
			return Node.GrenadeVariants.IsEmpty() ? Node.GrenadeOverride.Get() : nullptr;
		}
		if (Node.GrenadeOverride || Node.GrenadeVariants.Num() != Node.RequiresAny.Num())
		{
			return nullptr;
		}
		return Node.GrenadeVariants.FindRef(Parent).Get();
	}
}

const FArenaTalentNode* UArenaProgressionDefinition::FindNode(FName Id) const
{
	return Nodes.FindByPredicate([Id](const FArenaTalentNode& Node)
	{
		return Node.Id == Id;
	});
}

EArenaPurchaseResult UArenaProgressionDefinition::Evaluate(FName Id, const TArray<FName>& Owned, int32 Balance, FName* OutConflict) const
{
	if (OutConflict)
	{
		*OutConflict = NAME_None;
	}
	const FArenaTalentNode* Candidate = FindNode(Id);
	if (!Candidate || Id.IsNone() || Candidate->Cost <= 0 || Candidate->ChoiceGroup.IsNone())
	{
		return EArenaPurchaseResult::Unknown;
	}
	if (Owned.Contains(Id))
	{
		return EArenaPurchaseResult::Owned;
	}

	bool bHasParent = Candidate->RequiresAny.IsEmpty();
	for (FName Previous : Owned)
	{
		const FArenaTalentNode* Node = FindNode(Previous);
		if (Node && Node->Slot == Candidate->Slot)
		{
			if (Node->ChoiceGroup == Candidate->ChoiceGroup ||
				(!Node->Route.IsNone() && !Candidate->Route.IsNone() && Node->Route != Candidate->Route))
			{
				if (OutConflict)
				{
					*OutConflict = Node->Id;
				}
				return EArenaPurchaseResult::Excluded;
			}
			bHasParent |= Candidate->RequiresAny.Contains(Previous);
		}
	}
	if (!bHasParent)
	{
		return EArenaPurchaseResult::Prerequisite;
	}
	return Balance < Candidate->Cost ? EArenaPurchaseResult::Insufficient : EArenaPurchaseResult::Available;
}

FGameplayTag UArenaProgressionDefinition::GetSlotTag(EArenaTalentSlot Slot)
{
	switch (Slot)
	{
	case EArenaTalentSlot::Primary:
		return TAG_LoadoutType_Grenade_PrimaryGrenade;
	case EArenaTalentSlot::Secondary:
		return TAG_LoadoutType_Grenade_SecondaryGrenade;
	case EArenaTalentSlot::Mobility:
		return TAG_LoadoutType_Ability_MovementAbility;
	case EArenaTalentSlot::Deployment:
		return TAG_LoadoutType_Ability_DeploymentAbility;
	default:
		return FGameplayTag();
	}
}

FArenaTalentBuild UArenaProgressionDefinition::Resolve(EArenaTalentSlot Slot, const TArray<FName>& Owned, const FArenaStartingLoadout& Base) const
{
	FArenaTalentBuild Build;
	if (Slot == EArenaTalentSlot::Primary || Slot == EArenaTalentSlot::Secondary)
	{
		Build.Item = Slot == EArenaTalentSlot::Primary ? Base.PrimaryItem : Base.SecondaryItem;
		FArenaItemGrant Grant;
		if (!Grant.Resolve(Build.Item, GetSlotTag(Slot)))
		{
			return Build;
		}
		const UArenaGrenadeDefinitionData* Current = Grant.Grenade;

		// Owned is a purchase log. A shared finisher must follow exactly one of its declared parents.
		FName Previous;
		for (FName Id : Owned)
		{
			const FArenaTalentNode* Node = FindNode(Id);
			if (!Node || Node->Slot != Slot)
			{
				continue;
			}

			if (Node->RequiresAny.IsEmpty() != Previous.IsNone() || (!Previous.IsNone() && !Node->RequiresAny.Contains(Previous)))
			{
				return Build;
			}
			for (FName Parent : Node->RequiresAny)
			{
				if (Parent != Previous && Owned.Contains(Parent))
				{
					return Build;
				}
			}
			Current = GrenadeForNode(*Node, Previous);
			if (!FArenaItemGrant::SupportsGrenade(GetSlotTag(Slot), Current))
			{
				return Build;
			}
			Previous = Id;
		}
		Build.Grenade = Current;
		return Build;
	}

	for (FName Id : Owned)
	{
		const FArenaTalentNode* Node = FindNode(Id);
		if (!Node || Node->Slot != Slot)
		{
			continue;
		}
		if (!HasValidSkillNode(*Node))
		{
			return {};
		}
		if (Node->Item)
		{
			FArenaItemGrant Grant;
			if (Build.Item || !Grant.Resolve(Node->Item, GetSlotTag(Slot)))
			{
				return {};
			}
			Build.Item = Node->Item;
			Build.Deployment = Grant.Deployment;
		}
		else if (!Build.Item)
		{
			return {};
		}
		if (Slot == EArenaTalentSlot::Deployment && Node->GroundArea)
		{
			Build.GroundArea = Node->GroundArea;
		}
		Build.Modifiers.Append(Node->Modifiers);
	}
	return Build;
}

bool UArenaProgressionDefinition::SupportsLoadout(const FArenaStartingLoadout& Base) const
{
	FArenaItemGrant Grant;
	return Grant.Resolve(Base.PrimaryItem, TAG_LoadoutType_Grenade_PrimaryGrenade) &&
		Grant.Resolve(Base.SecondaryItem, TAG_LoadoutType_Grenade_SecondaryGrenade);
}

bool UArenaProgressionDefinition::IsConfigured() const
{
	if (KillAward < 0 || DeathAward < 0 || Nodes.IsEmpty())
	{
		return false;
	}

	TSet<FName> Ids;
	for (const FArenaTalentNode& Node : Nodes)
	{
		if (Node.Id.IsNone() || Ids.Contains(Node.Id) || Node.ChoiceGroup.IsNone() || Node.Cost <= 0)
		{
			return false;
		}
		Ids.Add(Node.Id);
		TSet<FName> Parents;
		for (FName Required : Node.RequiresAny)
		{
			const FArenaTalentNode* Parent = FindNode(Required);
			if (!Parent || Parents.Contains(Required) || Parent->Slot != Node.Slot || Parent->ChoiceGroup == Node.ChoiceGroup ||
				(!Node.Route.IsNone() && !Parent->Route.IsNone() && Node.Route != Parent->Route))
			{
				return false;
			}
			Parents.Add(Required);
		}
		if (Node.Slot == EArenaTalentSlot::Primary || Node.Slot == EArenaTalentSlot::Secondary)
		{
			if (Parents.IsEmpty())
			{
				Parents.Add(NAME_None);
			}
			TSet<const UArenaGrenadeDefinitionData*> Variants;
			for (FName Parent : Parents)
			{
				const UArenaGrenadeDefinitionData* Grenade = GrenadeForNode(Node, Parent);
				if (!FArenaItemGrant::SupportsGrenade(GetSlotTag(Node.Slot), Grenade) || Variants.Contains(Grenade))
				{
					return false;
				}
				Variants.Add(Grenade);
			}
			continue;
		}

		FArenaItemGrant Grant;
		if (!HasValidSkillNode(Node) || (Node.Item && !Grant.Resolve(Node.Item, GetSlotTag(Node.Slot))))
		{
			return false;
		}
	}

	// Reject every cyclic edge, even if a second, valid alternative would make one node reachable.
	TSet<FName> Ordered;
	while (Ordered.Num() < Nodes.Num())
	{
		const int32 Before = Ordered.Num();
		for (const FArenaTalentNode& Node : Nodes)
		{
			if (!Ordered.Contains(Node.Id) && !Node.RequiresAny.ContainsByPredicate([&Ordered](FName Parent)
			{
				return !Ordered.Contains(Parent);
			}))
			{
				Ordered.Add(Node.Id);
			}
		}
		if (Before == Ordered.Num())
		{
			return false;
		}
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult UArenaProgressionDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Parent = Super::IsDataValid(Context);
	if (!IsConfigured())
	{
		Context.AddError(NSLOCTEXT("ArenaProgression", "InvalidContent", "Check the item grants and inputs, deployment fragments, grenade slots and variants, prices, groups and prerequisites."));
		return EDataValidationResult::Invalid;
	}
	for (const FArenaTalentNode& Node : Nodes)
	{
		if (Node.Title.IsEmpty() || Node.Description.IsEmpty())
		{
			Context.AddError(FText::Format(NSLOCTEXT("ArenaProgression", "MissingNodeText", "Node {0} needs a title and description."), FText::FromName(Node.Id)));
			return EDataValidationResult::Invalid;
		}
	}
	return CombineDataValidationResults(Parent, EDataValidationResult::Valid);
}
#endif
