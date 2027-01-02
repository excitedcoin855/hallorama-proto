#include "HalloramaEntityActor.h"
#include "HalloramaInteractableComponent.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaProtoModule.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

AHalloramaEntityActor::AHalloramaEntityActor()
{
	// Strictly dirty-flag driven — zero per-frame polling.
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("EntityMesh"));
	SetRootComponent(MeshComponent);
	MeshComponent->SetMobility(EComponentMobility::Movable);

	InteractableComponent = CreateDefaultSubobject<UHalloramaInteractableComponent>(TEXT("Interactable"));
	InteractableComponent->SetupAttachment(MeshComponent);
	InteractableComponent->bInteractionEnabled = false;

	StateVisuals.SetNum(3);
}

void AHalloramaEntityActor::ConfigureDefaultInteraction()
{
	if (!InteractableComponent)
	{
		return;
	}
	if (EntityId == TEXT("D01.PowerCore.01"))
	{
		InteractableComponent->bInteractionEnabled = true;
		InteractableComponent->ActionType = EHalloramaInteractAction::SetWorldVar;
		InteractableComponent->InteractLabel = TEXT("Overload PowerCore");
		InteractableComponent->TargetVarKey = TEXT("AB");
		InteractableComponent->TargetStateValue = 2;
		InteractableComponent->TriggerDeadlineId = TEXT("TM_D12_AriaRescue");
		InteractableComponent->EmitSignalId = TEXT("SIG_D01_PowerCoreOverloaded");
	}
	else if (EntityId == TEXT("D01.Watchtower.02"))
	{
		InteractableComponent->bInteractionEnabled = true;
		InteractableComponent->ActionType = EHalloramaInteractAction::SetWorldVar;
		InteractableComponent->InteractLabel = TEXT("Rewire Watchtower");
		InteractableComponent->TargetVarKey = TEXT("AC");
		InteractableComponent->TargetStateValue = 2;
		InteractableComponent->EmitSignalId = TEXT("SIG_D01_WatchtowerRewired");
	}
	else if (EntityId == TEXT("D12.AriaRescue"))
	{
		InteractableComponent->bInteractionEnabled = true;
		InteractableComponent->ActionType = EHalloramaInteractAction::AriaRescueOrBeacon;
		InteractableComponent->TargetVarKey = TEXT("SV");
		InteractableComponent->TriggerCutsceneId = TEXT("CS_D12_AriaOutcome");
		InteractableComponent->EmitSignalId = TEXT("SIG_D12_AriaOutcome");
	}
	else if (EntityId == TEXT("D12.SkyGate.01"))
	{
		InteractableComponent->bInteractionEnabled = true;
		InteractableComponent->ActionType = EHalloramaInteractAction::SetWorldVar;
		InteractableComponent->InteractLabel = TEXT("Force Open SkyGate");
		InteractableComponent->TargetVarKey = TEXT("LA");
		InteractableComponent->TargetStateValue = 1;
	}
	else
	{
		InteractableComponent->bInteractionEnabled = false;
	}
	InteractableComponent->RefreshCachedPrompt();
}

void AHalloramaEntityActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyPreviewVisualFromSlot(0);
}

void AHalloramaEntityActor::PostLoad()
{
	Super::PostLoad();
	if (!IsTemplate())
	{
		ApplyPreviewVisualFromSlot(0);
	}
}

#if WITH_EDITOR
void AHalloramaEntityActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	ApplyPreviewVisualFromSlot(0);
}
#endif

void AHalloramaEntityActor::ApplyPreviewVisualFromSlot(uint8 SlotIndex)
{
	if (!MeshComponent || StateVisuals.Num() <= SlotIndex)
	{
		return;
	}
	const FHalloramaEntityStateVisual& Visual = StateVisuals[SlotIndex];
	if (Visual.Mesh)
	{
		MeshComponent->SetStaticMesh(Visual.Mesh);
	}
	if (Visual.Material)
	{
		MeshComponent->SetMaterial(0, Visual.Material);
	}
	MeshComponent->SetVisibility(Visual.bVisible, true);
	MeshComponent->SetCollisionEnabled(Visual.bCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
}

void AHalloramaEntityActor::BeginPlay()
{
	Super::BeginPlay();

	if (!BoundWorldState.IsValid())
	{
		if (!WorldVarKey.IsNone())
		{
			if (UWorld* World = GetWorld())
			{
				if (UGameInstance* GI = World->GetGameInstance())
				{
					BindWorldState(GI->GetSubsystem<UHalloramaWorldStateSubsystem>());
				}
			}
		}
		else
		{
			ApplyPreviewVisualFromSlot(0);
		}
	}
}

void AHalloramaEntityActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindWorldState();
	Super::EndPlay(EndPlayReason);
}

void AHalloramaEntityActor::BindWorldState(UHalloramaWorldStateSubsystem* InWorldState)
{
	UnbindWorldState();
	if (!InWorldState || WorldVarKey.IsNone())
	{
		return;
	}

	BoundWorldState = InWorldState;
	SubscriptionHandle = InWorldState->SubscribeVar(
		WorldVarKey,
		FOnHalloramaVarChanged::FDelegate::CreateUObject(this, &AHalloramaEntityActor::HandleWorldVarChanged)
	);
	ApplyState(InWorldState->GetVar(WorldVarKey), TEXT("initial_bind"));
}

void AHalloramaEntityActor::UnbindWorldState()
{
	if (UHalloramaWorldStateSubsystem* WS = BoundWorldState.Get())
	{
		if (SubscriptionHandle.IsValid() && !WorldVarKey.IsNone())
		{
			WS->UnsubscribeVar(WorldVarKey, SubscriptionHandle);
		}
	}
	SubscriptionHandle.Reset();
	BoundWorldState.Reset();
}

bool AHalloramaEntityActor::ConfigureFromEntityJson(const FString& EntityJsonPath, FString& OutError)
{
	FString RawJson;
	if (!FFileHelper::LoadFileToString(RawJson, *EntityJsonPath))
	{
		OutError = FString::Printf(TEXT("Cannot read entity JSON: %s"), *EntityJsonPath);
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJson);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("Invalid entity JSON: %s"), *EntityJsonPath);
		return false;
	}

	EntityId = Root->GetStringField(TEXT("entity_id"));
	FString VarStr;
	if (Root->TryGetStringField(TEXT("world_var"), VarStr) && !VarStr.IsEmpty())
	{
		WorldVarKey = FName(*VarStr);
	}
	else
	{
		WorldVarKey = NAME_None;
	}

	const FString SafeFolder = EntityId.Replace(TEXT("."), TEXT("_"));
	const FString Slug = SafeFolder.ToLower();
	FString BaseUePath = FString::Printf(TEXT("/Game/Entities/%s"), *SafeFolder);
	Root->TryGetStringField(TEXT("ue_asset_path"), BaseUePath);

	const TSharedPtr<FJsonObject>* StatesObjPtr = nullptr;
	if (!Root->TryGetObjectField(TEXT("states"), StatesObjPtr) || !StatesObjPtr)
	{
		OutError = FString::Printf(TEXT("Missing 'states' object in %s"), *EntityJsonPath);
		return false;
	}

	if (StateVisuals.Num() < 3)
	{
		StateVisuals.SetNum(3);
	}
	static const TCHAR* SlotNames[3] = { TEXT("Intact_0"), TEXT("Taken_1"), TEXT("Broken_2") };
	for (int32 i = 0; i < 3; ++i)
	{
		const TSharedPtr<FJsonObject>* SlotPtr = nullptr;
		if (!(*StatesObjPtr)->TryGetObjectField(SlotNames[i], SlotPtr) || !SlotPtr)
		{
			continue;
		}
		FHalloramaEntityStateVisual& Visual = StateVisuals[i];
		bool bVis = true;
		bool bCol = true;
		(*SlotPtr)->TryGetBoolField(TEXT("visible"), bVis);
		(*SlotPtr)->TryGetBoolField(TEXT("collision"), bCol);
		Visual.bVisible = bVis;
		Visual.bCollision = bCol;

		const FString StateTag = FString(SlotNames[i]).ToLower();
		const FString MeshPath = FString::Printf(TEXT("%s/SM_%s_%s.SM_%s_%s"), *BaseUePath, *Slug, *StateTag, *Slug, *StateTag);
		const FString MatPath = FString::Printf(TEXT("%s/MI_%s_%s.MI_%s_%s"), *BaseUePath, *Slug, *StateTag, *Slug, *StateTag);

		Visual.Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *MeshPath));
		Visual.Material = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *MatPath));
	}

	CurrentAppliedState = 255;
	ConfigureDefaultInteraction();
	return true;
}

void AHalloramaEntityActor::HandleWorldVarChanged(FName, uint8, uint8 NewValue, const FString& Reason)
{
	ApplyState(NewValue, Reason);
}

void AHalloramaEntityActor::ApplyState(uint8 StateValue, const FString& Reason)
{
	if (StateVisuals.Num() < 3)
	{
		StateVisuals.SetNum(3);
	}
	const uint8 ClampedIdx = static_cast<uint8>(FMath::Clamp<int32>(StateValue, 0, 2));
	if (CurrentAppliedState == ClampedIdx)
	{
		return;
	}

	const FHalloramaEntityStateVisual& Visual = StateVisuals[ClampedIdx];
	if (MeshComponent)
	{
		if (Visual.Mesh)
		{
			MeshComponent->SetStaticMesh(Visual.Mesh);
		}
		if (Visual.Material)
		{
			MeshComponent->SetMaterial(0, Visual.Material);
		}
		MeshComponent->SetVisibility(Visual.bVisible, true);
		MeshComponent->SetCollisionEnabled(Visual.bCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	}

	const uint8 Prev = CurrentAppliedState;
	CurrentAppliedState = ClampedIdx;
	++SwapCount;

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("entity_id"), EntityId);
	Payload->SetStringField(TEXT("world_var"), WorldVarKey.ToString());
	Payload->SetNumberField(TEXT("old_state"), Prev == 255 ? -1 : static_cast<int32>(Prev));
	Payload->SetNumberField(TEXT("new_state"), ClampedIdx);
	Payload->SetStringField(TEXT("reason"), Reason);
	FHalloramaTraceLogger::GetDefault()->LogEvent(TEXT("entity_state_swapped"), Payload);
}
