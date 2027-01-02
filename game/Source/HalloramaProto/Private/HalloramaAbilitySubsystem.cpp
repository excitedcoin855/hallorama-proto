#include "HalloramaAbilitySubsystem.h"
#include "HalloramaAttributeSet.h"
#include "HalloramaCharacter.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaAnimSequenceSubsystem.h"
#include "HalloramaTypes.h"
#include "HalloramaProtoModule.h"
#include "AbilitySystemComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void UHalloramaAbilitySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHalloramaWorldStateSubsystem>();
	Collection.InitializeDependency<UHalloramaSignalBusSubsystem>();
	Collection.InitializeDependency<UHalloramaAnimSequenceSubsystem>();

	FString Err;
	if (!LoadAbilitiesFromDir(HalloramaRepoPaths::GetAbilitiesDir(), Err))
	{
		UE_LOG(LogHallorama, Warning, TEXT("AbilitySubsystem load warning: %s"), *Err);
	}
}

void UHalloramaAbilitySubsystem::Deinitialize()
{
	GrantedDefObjects.Empty();
	CooldownReadyAt.Empty();
	OnAbilityExecuted.Clear();
	Super::Deinitialize();
}

void UHalloramaAbilitySubsystem::SetDependenciesForTest(
	UHalloramaWorldStateSubsystem* InWS,
	UHalloramaSignalBusSubsystem* InSB,
	UHalloramaAnimSequenceSubsystem* InAnim
)
{
	WSOverride = InWS;
	SBOverride = InSB;
	AnimOverride = InAnim;
}

UHalloramaWorldStateSubsystem* UHalloramaAbilitySubsystem::ResolveWS() const
{
	if (UHalloramaWorldStateSubsystem* O = WSOverride.Get()) return O;
	if (UGameInstance* GI = GetGameInstance()) return GI->GetSubsystem<UHalloramaWorldStateSubsystem>();
	return nullptr;
}

UHalloramaSignalBusSubsystem* UHalloramaAbilitySubsystem::ResolveSB() const
{
	if (UHalloramaSignalBusSubsystem* O = SBOverride.Get()) return O;
	if (UGameInstance* GI = GetGameInstance()) return GI->GetSubsystem<UHalloramaSignalBusSubsystem>();
	return nullptr;
}

UHalloramaAnimSequenceSubsystem* UHalloramaAbilitySubsystem::ResolveAnim() const
{
	if (UHalloramaAnimSequenceSubsystem* O = AnimOverride.Get()) return O;
	if (UGameInstance* GI = GetGameInstance()) return GI->GetSubsystem<UHalloramaAnimSequenceSubsystem>();
	return nullptr;
}

bool UHalloramaAbilitySubsystem::LoadAbilitiesFromDir(const FString& AbilitiesDir, FString& OutError)
{
	Definitions.Empty();
	QuickSlots.Empty();
	if (!IFileManager::Get().DirectoryExists(*AbilitiesDir))
	{
		return true;
	}
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(AbilitiesDir, TEXT("*.json")), true, false);
	Files.Sort();

	int32 SlotCursor = 0;
	for (const FString& FileName : Files)
	{
		const FString FullPath = FPaths::Combine(AbilitiesDir, FileName);
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *FullPath))
		{
			OutError = FString::Printf(TEXT("Failed reading ability JSON: %s"), *FullPath);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("Invalid JSON in ability file: %s"), *FullPath);
			return false;
		}

		FHalloramaAbilityDefinition Def;
		Def.AbilityId = Root->GetStringField(TEXT("ability_id"));
		Root->TryGetStringField(TEXT("kind"), Def.Kind);
		Root->TryGetStringField(TEXT("display_name"), Def.DisplayName);
		Root->TryGetStringField(TEXT("target_mode"), Def.TargetMode);
		double Num = 0.0;
		if (Root->TryGetNumberField(TEXT("range"), Num)) Def.Range = static_cast<float>(Num);
		if (Root->TryGetNumberField(TEXT("dash_distance"), Num)) Def.DashDistance = static_cast<float>(Num);
		if (Root->TryGetNumberField(TEXT("duration_sec"), Num)) Def.DurationSec = static_cast<float>(Num);
		Root->TryGetStringField(TEXT("animation_sequence_id"), Def.AnimSeqId);
		Root->TryGetStringField(TEXT("vfx_cue"), Def.VfxCue);

		const TSharedPtr<FJsonObject>* CostPtr = nullptr;
		if (Root->TryGetObjectField(TEXT("cost"), CostPtr) && CostPtr)
		{
			(*CostPtr)->TryGetStringField(TEXT("resource"), Def.CostResource);
			double Amt = 0.0;
			if ((*CostPtr)->TryGetNumberField(TEXT("amount"), Amt)) Def.CostAmount = static_cast<float>(Amt);
			(*CostPtr)->TryGetNumberField(TEXT("cooldown_sec"), Def.CooldownSec);
		}

		auto ReadTagArr = [&](const TCHAR* Field, TArray<FName>& OutArr)
		{
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (Root->TryGetArrayField(Field, Arr) && Arr)
			{
				for (const TSharedPtr<FJsonValue>& V : *Arr)
				{
					if (V.IsValid() && V->Type == EJson::String) OutArr.Add(FName(*V->AsString()));
				}
			}
		};
		ReadTagArr(TEXT("granted_tags"), Def.GrantedTags);
		ReadTagArr(TEXT("blocked_by_tags"), Def.BlockedByTags);
		ReadTagArr(TEXT("removes_tags"), Def.RemovesTags);

		const TArray<TSharedPtr<FJsonValue>>* EffPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("effects"), EffPtr) && EffPtr)
		{
			for (const TSharedPtr<FJsonValue>& V : *EffPtr)
			{
				if (!V.IsValid() || V->Type != EJson::Object) continue;
				const TSharedPtr<FJsonObject> EO = V->AsObject();
				FHalloramaAbilityEffect Eff;
				Eff.VarKey = FName(*EO->GetStringField(TEXT("var")));
				Eff.SetValue = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(EO->GetNumberField(TEXT("set_value"))), 0, 255));
				EO->TryGetStringField(TEXT("reason"), Eff.Reason);
				Def.Effects.Add(Eff);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* SigPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("emits_signals"), SigPtr) && SigPtr)
		{
			for (const TSharedPtr<FJsonValue>& V : *SigPtr)
			{
				if (V.IsValid() && V->Type == EJson::String) Def.EmitsSignals.Add(V->AsString());
			}
		}

		Definitions.Add(Def.AbilityId, Def);
		if (SlotCursor < 4)
		{
			QuickSlots.Add(SlotCursor++, Def.AbilityId);
		}
	}
	return true;
}

void UHalloramaAbilitySubsystem::GrantAllAbilitiesToASC(UAbilitySystemComponent* ASC, AActor* OwnerActor, AActor* AvatarActor)
{
	if (!ASC || !OwnerActor)
	{
		return;
	}
	// Guarantee InitAbilityActorInfo(Owner, Avatar) runs before granting specs (Tightening 1)
	ASC->InitAbilityActorInfo(OwnerActor, AvatarActor ? AvatarActor : OwnerActor);
	// Ensure AttributeSet subobject is registered even in headless UWorld::CreateWorld tests without BeginPlay.
	if (!ASC->GetSet<UHalloramaAttributeSet>())
	{
		if (AHalloramaCharacter* HChar = Cast<AHalloramaCharacter>(AvatarActor ? AvatarActor : OwnerActor))
		{
			if (UHalloramaAttributeSet* Set = HChar->GetAttributeSet())
			{
				ASC->AddAttributeSetSubobject(Set);
			}
		}
	}

	for (const TPair<FString, FHalloramaAbilityDefinition>& Pair : Definitions)
	{
		UHalloramaAbilityDefObject* DefObj = NewObject<UHalloramaAbilityDefObject>(this);
		DefObj->Def = Pair.Value;
		GrantedDefObjects.Add(DefObj);

		FGameplayAbilitySpec Spec(UHalloramaDataGameplayAbility::StaticClass(), 1, INDEX_NONE, DefObj);
		ASC->GiveAbility(Spec);
	}
}

bool UHalloramaAbilitySubsystem::ExecuteGrantedDef(
	UAbilitySystemComponent* ASC,
	const FHalloramaAbilityDefinition& Def,
	FString& OutFeedback,
	double NowSecOverride
)
{
	const double NowSec = NowSecOverride >= 0.0
		? NowSecOverride
		: ((ASC && ASC->GetWorld()) ? ASC->GetWorld()->GetTimeSeconds() : 0.0);
	double& ReadyAt = CooldownReadyAt.FindOrAdd(Def.AbilityId);
	const bool bOk = UHalloramaDataGameplayAbility::ExecuteDefinitionOnActor(
		ASC,
		Def,
		ResolveWS(),
		ResolveSB(),
		ResolveAnim(),
		NowSec,
		ReadyAt,
		OutFeedback
	);
	OnAbilityExecuted.Broadcast(Def.AbilityId, bOk, OutFeedback);
	return bOk;
}

bool UHalloramaAbilitySubsystem::ActivateAbilityById(
	UAbilitySystemComponent* ASC,
	const FString& AbilityId,
	FString& OutFeedback,
	double NowSecOverride
)
{
	if (ASC && (!ASC->AbilityActorInfo.IsValid() || !ASC->AbilityActorInfo->OwnerActor.IsValid()))
	{
		if (AActor* Owner = ASC->GetOwner())
		{
			ASC->InitAbilityActorInfo(Owner, Owner);
		}
	}
	const FHalloramaAbilityDefinition* Def = Definitions.Find(AbilityId);
	if (!Def)
	{
		OutFeedback = FString::Printf(TEXT("Unknown ability_id: %s"), *AbilityId);
		OnAbilityExecuted.Broadcast(AbilityId, false, OutFeedback);
		return false;
	}
	return ExecuteGrantedDef(ASC, *Def, OutFeedback, NowSecOverride);
}

void UHalloramaAbilitySubsystem::SetQuickSlotAbility(int32 SlotIndex, const FString& AbilityId)
{
	QuickSlots.Add(SlotIndex, AbilityId);
}

FString UHalloramaAbilitySubsystem::GetQuickSlotAbility(int32 SlotIndex) const
{
	const FString* Found = QuickSlots.Find(SlotIndex);
	return Found ? *Found : FString();
}

TArray<FString> UHalloramaAbilitySubsystem::GetAllAbilityIds() const
{
	TArray<FString> Ids;
	Definitions.GetKeys(Ids);
	Ids.Sort();
	return Ids;
}
