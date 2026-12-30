// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Character/ArenaCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "EngineGlobals.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Equipment/ArenaEquipmentDefinition.h"
#include "Equipment/ArenaEquipmentInstance.h"
#include "GameFramework/WorldSettings.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/InventoryFragment_EquippableItem.h"
#include "Inventory/InventoryFragment_GrenadeDef.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraSimCache.h"
#include "NiagaraSimCacheFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "System/ArenaSystemStatics.h"
#include "Teams/ArenaTeamAgentInterface.h"
#include "UI/ArenaUIColorLibrary.h"
#include "Weapon/ArenaGrenadeBase.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaGrenadeFactionTest, "Arena.Grenade.Primary.Faction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaGrenadeFactionTest::RunTest(const FString& Parameters)
{
	const uint64 InitialFrame = GFrameCounter;
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	World->GetWorldSettings()->NotifyBeginPlay();
	ON_SCOPE_EXIT
	{
		World->BeginTearingDown();
		World->EndPlay(EEndPlayReason::Quit);
		Instance->Shutdown();
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		GFrameCounter = InitialFrame;
	};

	AArenaCharacter* Wielder = World->SpawnActor<AArenaCharacter>();
	UStaticMesh* Disc = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Weapons/Grenade/Mesh/SM_Grenade_Disc.SM_Grenade_Disc"));
	const FNiagaraVariable Faction(FNiagaraTypeDefinition::GetColorDef(), TEXT("User.FactionColor"));
	if (!TestNotNull(TEXT("Wielder spawns"), Wielder) || !TestNotNull(TEXT("Disc loads"), Disc))
	{
		return false;
	}
	USkeletalMeshComponent* DisplayMesh = Wielder->GetDisplayMesh();
	if (!TestNotNull(TEXT("Character has a display mesh"), DisplayMesh))
	{
		return false;
	}
	USkeletalMesh* Hero = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/Characters/PMH_Character/Final_Chara_Textured/Runtime/SK_Character_UVed.SK_Character_UVed"));
	if (!TestNotNull(TEXT("The playable character mesh loads"), Hero))
	{
		return false;
	}
	DisplayMesh->SetSkeletalMeshAsset(Hero);
	TestEqual(TEXT("The disc socket follows the left hand"), DisplayMesh->GetSocketBoneName(TEXT("Toss_l")), FName(TEXT("hand_l")));
	TestEqual(TEXT("The grenade socket follows the right hand IK bone"), DisplayMesh->GetSocketBoneName(TEXT("Toss_r")), FName(TEXT("ik_hand_r")));

	IArenaTeamAgentInterface* Agent = CastChecked<IArenaTeamAgentInterface>(Wielder);
	const auto CheckDisc = [this, Disc](AActor* Actor, const FLinearColor& Expected)
	{
		UStaticMeshComponent* Mesh = Actor ? Actor->FindComponentByClass<UStaticMeshComponent>() : nullptr;
		if (TestNotNull(TEXT("Cosmetic mesh exists"), Mesh))
		{
			TestTrue(TEXT("Uses the disc mesh"), Mesh->GetStaticMesh() == Disc);
			TestFalse(TEXT("Visual mesh has no gameplay collision"), Mesh->IsCollisionEnabled());
			FLinearColor Actual = FLinearColor::Transparent;
			const UMaterialInterface* Material = Mesh->GetMaterial(0);
			TestTrue(TEXT("Ring accepts faction state"), Material && Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("FactionColor")), Actual));
			if (FApp::CanEverRender())
			{
				TestTrue(TEXT("Ring matches the team palette"), Actual.Equals(Expected));
			}
		}
		return Mesh;
	};

	struct FTrackedThrow
	{
		TWeakObjectPtr<AArenaGrenadeBase> Projectile;
		TWeakObjectPtr<UNiagaraComponent> Trail;
		TWeakObjectPtr<UStaticMeshComponent> Body;
		FQuat LaunchRotation;
		FQuat PreviousRotation;
		FLinearColor TeamColor;
		TArray<FVector> Path;
	};
	TArray<FTrackedThrow> Throws;
	for (const TCHAR* Name : {TEXT("Shuriken"), TEXT("Fan"), TEXT("Rapid")})
	{
		const FString ItemPath = FString::Printf(TEXT("/Game/Blueprints/Weapon/Grenade/PrimaryGrenade/%sGrenade/ID_%sGrenade.ID_%sGrenade_C"), Name, Name, Name);
		UClass* ItemClass = LoadClass<UArenaInventoryItemDefinition>(nullptr, *ItemPath);
		if (!TestNotNull(*ItemPath, ItemClass))
		{
			return false;
		}

		const UArenaInventoryItemDefinition* Item = ItemClass->GetDefaultObject<UArenaInventoryItemDefinition>();
		const auto* Grenade = Cast<UInventoryFragment_GrenadeDef>(Item->FindFragmentByClass(UInventoryFragment_GrenadeDef::StaticClass()));
		const auto* Equippable = Cast<UInventoryFragment_EquippableItem>(Item->FindFragmentByClass(UInventoryFragment_EquippableItem::StaticClass()));
		const UArenaGrenadeDefinitionData* Definition = Grenade ? Grenade->GetGrenadeDefinitionData() : nullptr;
		const UArenaEquipmentDefinition* Equipment = Equippable && Equippable->EquipmentDefinition ? Equippable->EquipmentDefinition.GetDefaultObject() : nullptr;
		if (!TestNotNull(TEXT("Inventory item resolves projectile"), Definition) ||
			!TestNotNull(TEXT("Inventory item resolves equipment"), Equipment) ||
			!TestNotNull(TEXT("Projectile has a trail"), Definition->TrailEffect.Get()))
		{
			return false;
		}
		TestTrue(TEXT("Trail exposes a per-instance team input"), Definition->TrailEffect->GetExposedParameters().IndexOf(Faction) != INDEX_NONE);

		Agent->SetGenericTeamId(FGenericTeamId::NoTeam);
		UArenaEquipmentInstance* InstanceForItem = NewObject<UArenaEquipmentInstance>(Wielder);
		InstanceForItem->SpawnEquipmentActors(Equipment->ActorsToSpawn);
		const TArray<AActor*> Held = InstanceForItem->GetSpawnedActors();
		if (!TestEqual(TEXT("One held cosmetic"), Held.Num(), 1) || !TestNotNull(TEXT("Held disc spawns"), Held[0]))
		{
			return false;
		}
		const USceneComponent* Grip = Held[0]->GetRootComponent();
		TestTrue(TEXT("Disc attached to the displayed character"), Grip && Grip->GetAttachParent() == DisplayMesh);
		const UStaticMeshComponent* HeldBody = CheckDisc(Held[0], UArenaUIColorLibrary::GetTeamColor(INDEX_NONE, EArenaFactionColorRole::Primary));
		if (!Grip || !HeldBody)
		{
			return false;
		}
		TestEqual(TEXT("Every primary disc attaches to the left hand"), Grip->GetAttachSocketName(), FName(TEXT("Toss_l")));
		const auto GripRotation = [DisplayMesh, Grip, HeldBody]()
		{
			return DisplayMesh->GetSocketTransform(Grip->GetAttachSocketName()).GetRotation().Inverse() * HeldBody->GetComponentQuat();
		};
		const FQuat HeldRotation = GripRotation();
		++GFrameCounter;
		World->Tick(LEVELTICK_All, 1.f / 30.f);
		TestTrue(TEXT("Held disc stays fixed in the grip"), HeldRotation.Equals(GripRotation(), 0.001));

		for (const int32 TeamId : {1, 2})
		{
			Agent->SetGenericTeamId(IntegerToGenericTeamId(TeamId));
			const FLinearColor Color = UArenaUIColorLibrary::GetTeamColor(TeamId, EArenaFactionColorRole::Primary);
			CheckDisc(Held[0], Color);

			const FTransform Launch(FRotator(11.f, 37.f, 0.f), FVector(500, 175 * (Throws.Num() + 1), 300));
			AArenaGrenadeBase* Projectile = UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(World, Launch, Definition, Wielder, Wielder);
			if (!TestNotNull(TEXT("Production launch succeeds"), Projectile))
			{
				return false;
			}
			Agent->SetGenericTeamId(FGenericTeamId::NoTeam);
			TestEqual(TEXT("Thrown grenade retains its launch team"), Projectile->GetThrowerTeamId(), TeamId);
			TArray<AActor*> Attached;
			Projectile->GetAttachedActors(Attached);
			if (!TestEqual(TEXT("One projectile cosmetic"), Attached.Num(), 1) || !TestNotNull(TEXT("Thrown disc spawns"), Attached[0]))
			{
				return false;
			}
			TestTrue(TEXT("Cosmetic has projectile owner"), Attached[0]->GetOwner() == Projectile);
			TestTrue(TEXT("Disc is centered on the projectile"), Attached[0]->GetActorLocation().Equals(Launch.GetLocation(), 0.01f));
			UStaticMeshComponent* Body = CheckDisc(Attached[0], Color);
			if (!Body)
			{
				return false;
			}
			UNiagaraComponent* Trail = Projectile->FindComponentByClass<UNiagaraComponent>();
			if (FApp::CanEverRender() && TestNotNull(TEXT("Projectile spawned its trail"), Trail))
			{
				TestTrue(TEXT("Projectile uses its configured Niagara system"), Trail->GetAsset() == Definition->TrailEffect.Get());
				const FLinearColor TrailColor = Trail->GetOverrideParameters().GetParameterValueOrDefault(Faction, FLinearColor::Transparent);
				TestTrue(TEXT("Trail and ring share launch color"), TrailColor.Equals(Color));
			}
			const FQuat LaunchRotation = Projectile->GetActorQuat();
			const FQuat Rotation = LaunchRotation.Inverse() * Body->GetComponentQuat();
			TestTrue(TEXT("Disc leaves edge first"), FMath::IsNearlyZero(Rotation.GetAxisZ().X, 0.001));
			Throws.Add({Projectile, Trail, Body, LaunchRotation, Rotation, Color, {}});
		}
		InstanceForItem->DestroyEquipmentActors();
	}

	// Sample every tenth of a second at 30 fps, past the first second of flight.
	constexpr int32 FramesPerSample = 3;
	constexpr float SampleSeconds = 0.1f;
	constexpr int32 SampleCount = 12;
	for (int32 Sample = 0; Sample < SampleCount; ++Sample)
	{
		for (int32 Step = 0; Step < FramesPerSample; ++Step)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_All, SampleSeconds / FramesPerSample);
		}
		for (FTrackedThrow& Throw : Throws)
		{
			if (!TestNotNull(TEXT("Projectile remains in flight"), Throw.Projectile.Get()) ||
				!TestNotNull(TEXT("Disc remains attached in flight"), Throw.Body.Get()))
			{
				return false;
			}
			// Measure spin and bank in the moving tangent frame as the disc crosses the apex.
			const FVector Velocity = Throw.Projectile->GetVelocity();
			const FQuat Rotation = Velocity.Rotation().Quaternion().Inverse() * Throw.Body->GetComponentQuat();
			TestTrue(TEXT("Flying projectile has a direction"), !Velocity.IsNearlyZero());
			TestTrue(TEXT("Visual steering preserves collision orientation"), Throw.Projectile->GetActorQuat().Equals(Throw.LaunchRotation, 0.001));
			TestTrue(TEXT("Disc stays centered on the projectile"), Throw.Body->GetComponentLocation().Equals(Throw.Projectile->GetActorLocation(), 0.01));
			TestTrue(TEXT("Disc edge follows the trajectory"), FMath::IsNearlyZero(Rotation.GetAxisZ().X, 0.001));
			TestTrue(TEXT("Disc keeps its bank while turning"), Rotation.GetAxisZ().Equals(Throw.PreviousRotation.GetAxisZ(), 0.001));
			TestFalse(TEXT("Disc turns continuously in flight"), Rotation.Equals(Throw.PreviousRotation, 0.01));
			Throw.PreviousRotation = Rotation;
			if (Throw.Trail.IsValid())
			{
				TestTrue(TEXT("Ribbon contact follows the disc normal"), Throw.Trail->GetUpVector().Equals(Throw.Body->GetUpVector(), 0.001));
				TestTrue(TEXT("Ribbon follows flight without inheriting spin"), Throw.Trail->GetForwardVector().Equals(Velocity.GetSafeNormal(), 0.001));
			}
			if (Sample == 0 && Throw.Trail.IsValid())
			{
				int32 ActiveEmitters = 0;
				int32 TotalEmitters = 0;
				int32 Particles = 0;
				Throw.Trail->GatherDebugHudStats(ActiveEmitters, TotalEmitters, Particles);
				TestTrue(TEXT("At least two ribbon points spawn shortly after launch"), Particles >= 2);
			}
			Throw.Path.Add(Throw.Projectile->GetActorLocation());
		}
	}

	if (!FApp::CanEverRender())
	{
		return true;
	}

	for (const FTrackedThrow& Throw : Throws)
	{
		UNiagaraComponent* Trail = Throw.Trail.Get();
		if (!TestNotNull(TEXT("Trail remains attached in flight"), Trail))
		{
			continue;
		}
		UNiagaraSimCache* Frame = nullptr;
		const bool bCaptured = UNiagaraSimCacheFunctionLibrary::CaptureNiagaraSimCacheImmediate(
			NewObject<UNiagaraSimCache>(), {}, Trail, Frame);
		if (!TestTrue(TEXT("Can sample the live trail"), bCaptured && Frame))
		{
			continue;
		}

		TArray<FVector> Points;
		TArray<FLinearColor> Colors;
		for (FName Emitter : Frame->GetEmitterNames())
		{
			Frame->ReadPositionAttribute(Points, TEXT("Position"), Emitter);
			Frame->ReadColorAttribute(Colors, TEXT("Color"), Emitter);
		}
		const FString Name = Throw.Projectile->GetName();
		TestTrue(*FString::Printf(TEXT("%s still emits its launch color after the thrower changes team"), *Name),
			Colors.ContainsByPredicate([&Throw](const FLinearColor& Color)
			{
				return Color.Equals(Throw.TeamColor);
			}));

		// Allow one frame of travel for sampling and simulation order. A short tail can pass a particle count check.
		const double Tolerance = FVector::Distance(Throw.Path[0], Throw.Path[1]) / FramesPerSample;
		const auto HasPointNear = [&Points, Tolerance](const FVector& Position)
		{
			return Points.ContainsByPredicate([&Position, Tolerance](const FVector& Point)
			{
				return FVector::DistSquared(Point, Position) <= FMath::Square(Tolerance);
			});
		};
		TestFalse(*FString::Printf(TEXT("%s retires the trail older than one second"), *Name), HasPointNear(Throw.Path[0]));
		// Skip the exact lifetime boundary and the current frame. Positions 0.1 to 0.9 seconds old should remain.
		for (int32 Sample = 2; Sample < SampleCount - 1; ++Sample)
		{
			const float Age = (SampleCount - 1 - Sample) * SampleSeconds;
			TestTrue(*FString::Printf(TEXT("%s retains the trajectory from %.1f seconds ago"), *Name, Age),
				HasPointNear(Throw.Path[Sample]));
		}
	}
	return true;
}

#endif
