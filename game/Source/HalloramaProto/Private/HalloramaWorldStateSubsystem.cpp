#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaProtoModule.h"
#include "HalloramaTraceLogger.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void UHalloramaWorldStateSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TraceLogger = FHalloramaTraceLogger::GetDefault();

	FString LoadError;
	if (!LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), LoadError))
	{
		UE_LOG(LogHallorama, Error, TEXT("Failed to load world_vars.json: %s"), *LoadError);
	}
}

void UHalloramaWorldStateSubsystem::Deinitialize()
{
	KeySubscribers.Empty();
	AnyVarChanged.Clear();
	TagChangedDelegate.Clear();
	Super::Deinitialize();
}

void UHalloramaWorldStateSubsystem::SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger)
{
	TraceLogger = InLogger.IsValid() ? InLogger : FHalloramaTraceLogger::GetDefault();
}

bool UHalloramaWorldStateSubsystem::IsValidDynamicVarKey(FName Key)
{
	const FString S = Key.ToString();
	if (S.Len() < 2 || S.Len() > 48)
	{
		return false;
	}
	if (!FChar::IsAlpha(S[0]))
	{
		return false;
	}
	for (int32 i = 1; i < S.Len(); ++i)
	{
		const TCHAR C = S[i];
		if (!FChar::IsAlnum(C) && C != TEXT('_') && C != TEXT('.'))
		{
			return false;
		}
	}
	return true;
}

bool UHalloramaWorldStateSubsystem::IsValidDynamicTagName(FName TagName)
{
	const FString S = TagName.ToString();
	if (S.Len() < 2 || S.Len() > 64)
	{
		return false;
	}
	if (!FChar::IsAlpha(S[0]))
	{
		return false;
	}
	for (int32 i = 1; i < S.Len(); ++i)
	{
		const TCHAR C = S[i];
		if (!FChar::IsAlnum(C) && C != TEXT('_') && C != TEXT('.') && C != TEXT('-'))
		{
			return false;
		}
	}
	return true;
}

bool UHalloramaWorldStateSubsystem::ParseVariableSection(
	const TSharedPtr<FJsonObject>& SectionObj,
	bool bRequireTwoLetters,
	FString& OutError
)
{
	if (!SectionObj.IsValid())
	{
		return true;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : SectionObj->Values)
	{
		if ((bRequireTwoLetters && Pair.Key.Len() != 2) || !Pair.Value.IsValid() || Pair.Value->Type != EJson::Object)
		{
			OutError = FString::Printf(TEXT("Invalid variable entry: %s"), *Pair.Key);
			return false;
		}
		if (!bRequireTwoLetters && !IsValidDynamicVarKey(FName(*Pair.Key)))
		{
			OutError = FString::Printf(TEXT("Invalid dynamic variable key: %s"), *Pair.Key);
			return false;
		}

		const TSharedPtr<FJsonObject> DefObj = Pair.Value->AsObject();
		FHalloramaVarDefinition Def;
		Def.Key = FName(*Pair.Key);
		DefObj->TryGetStringField(TEXT("id"), Def.EntityId);
		DefObj->TryGetStringField(TEXT("description"), Def.Description);

		double DefaultNum = 0.0;
		if (!DefObj->TryGetNumberField(TEXT("default_value"), DefaultNum) || DefaultNum < 0.0 || DefaultNum > 255.0)
		{
			OutError = FString::Printf(TEXT("Variable '%s' default_value out of uint8 bounds"), *Pair.Key);
			return false;
		}
		Def.DefaultValue = static_cast<uint8>(FMath::RoundToInt(DefaultNum));

		FString PersistenceStr;
		if (!DefObj->TryGetStringField(TEXT("persistence"), PersistenceStr) ||
			!HalloramaStringUtil::StringToPersistence(PersistenceStr, Def.Persistence))
		{
			OutError = FString::Printf(TEXT("Variable '%s' has invalid persistence mode"), *Pair.Key);
			return false;
		}

		const TSharedPtr<FJsonObject>* StatesObjPtr = nullptr;
		if (DefObj->TryGetObjectField(TEXT("states"), StatesObjPtr) && StatesObjPtr)
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& StatePair : (*StatesObjPtr)->Values)
			{
				const int32 StateInt = FCString::Atoi(*StatePair.Key);
				if (StateInt >= 0 && StateInt <= 255)
				{
					Def.States.Add(static_cast<uint8>(StateInt), StatePair.Value->AsString());
				}
			}
		}

		Definitions.Add(Def.Key, Def);
		Values.Add(Def.Key, Def.DefaultValue);
	}
	return true;
}

bool UHalloramaWorldStateSubsystem::LoadDefinitionsFromFile(const FString& FilePath, FString& OutError)
{
	FString RawJson;
	if (!FFileHelper::LoadFileToString(RawJson, *FilePath))
	{
		OutError = FString::Printf(TEXT("Unable to read file: %s"), *FilePath);
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJson);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("Invalid JSON in: %s"), *FilePath);
		return false;
	}

	const TSharedPtr<FJsonObject>* VarsObjPtr = nullptr;
	if (!Root->TryGetObjectField(TEXT("variables"), VarsObjPtr) || !VarsObjPtr)
	{
		OutError = TEXT("Missing 'variables' object in world_vars.json");
		return false;
	}

	Definitions.Empty();
	Values.Empty();
	OwnedTagNames.Empty();
	MirroredGameplayTags.Reset();

	if (!ParseVariableSection(*VarsObjPtr, /*bRequireTwoLetters=*/true, OutError))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* DynVarsPtr = nullptr;
	if (Root->TryGetObjectField(TEXT("dynamic_variables"), DynVarsPtr) && DynVarsPtr)
	{
		if (!ParseVariableSection(*DynVarsPtr, /*bRequireTwoLetters=*/false, OutError))
		{
			return false;
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* TagsArrPtr = nullptr;
	if (Root->TryGetArrayField(TEXT("gameplay_tags"), TagsArrPtr) && TagsArrPtr)
	{
		for (const TSharedPtr<FJsonValue>& Val : *TagsArrPtr)
		{
			const FName TagName(*Val->AsString());
			if (IsValidDynamicTagName(TagName))
			{
				OwnedTagNames.Add(TagName);
			}
		}
		RebuildMirroredTagContainer();
	}

	return true;
}

EHalloramaSetResult UHalloramaWorldStateSubsystem::SetVar(
	FName Key,
	uint8 NewValue,
	const FString& Reason,
	bool bBypassLockForLoad
)
{
	const FHalloramaVarDefinition* Def = Definitions.Find(Key);
	if (!Def)
	{
		// Allow sparse dynamic variables (ADR-005); reject malformed keys or legacy unknown 2-letter keys.
		const FString KeyStr = Key.ToString();
		const bool bLegacyTwoLetter = (KeyStr.Len() == 2 && FChar::IsUpper(KeyStr[0]) && FChar::IsUpper(KeyStr[1]));
		if (bLegacyTwoLetter || !IsValidDynamicVarKey(Key))
		{
			if (TraceLogger.IsValid())
			{
				TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
				Payload->SetStringField(TEXT("var"), KeyStr);
				Payload->SetNumberField(TEXT("new"), NewValue);
				Payload->SetStringField(TEXT("result"), TEXT("unknown_key"));
				Payload->SetStringField(TEXT("reason"), Reason);
				TraceLogger->LogEvent(TEXT("world_var_rejected"), Payload);
			}
			return EHalloramaSetResult::UnknownKey;
		}
	}

	const uint8 OldValue = Values.FindRef(Key);
	if (NewValue == OldValue)
	{
		return EHalloramaSetResult::NoChange;
	}

	if (!bBypassLockForLoad && Def && Def->Persistence == EHalloramaPersistence::Locked && OldValue != Def->DefaultValue)
	{
		if (TraceLogger.IsValid())
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("var"), Key.ToString());
			Payload->SetNumberField(TEXT("old"), OldValue);
			Payload->SetNumberField(TEXT("new"), NewValue);
			Payload->SetStringField(TEXT("result"), TEXT("locked_rejected"));
			Payload->SetStringField(TEXT("reason"), Reason);
			TraceLogger->LogEvent(TEXT("world_var_rejected"), Payload);
		}
		return EHalloramaSetResult::LockedRejected;
	}

	Values.Add(Key, NewValue);

	if (TraceLogger.IsValid())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("var"), Key.ToString());
		Payload->SetNumberField(TEXT("old"), OldValue);
		Payload->SetNumberField(TEXT("new"), NewValue);
		Payload->SetStringField(TEXT("reason"), Reason);
		TraceLogger->LogEvent(TEXT("world_var_changed"), Payload);
	}

	if (FOnHalloramaVarChanged* Delegate = KeySubscribers.Find(Key))
	{
		Delegate->Broadcast(Key, OldValue, NewValue, Reason);
	}
	AnyVarChanged.Broadcast(Key, OldValue, NewValue, Reason);

	return EHalloramaSetResult::Ok;
}

uint8 UHalloramaWorldStateSubsystem::GetVar(FName Key) const
{
	if (const uint8* Val = Values.Find(Key))
	{
		return *Val;
	}
	if (const FHalloramaVarDefinition* Def = Definitions.Find(Key))
	{
		return Def->DefaultValue;
	}
	return 0;
}

bool UHalloramaWorldStateSubsystem::HasVar(FName Key) const
{
	return Definitions.Contains(Key) || Values.Contains(Key);
}

const FHalloramaVarDefinition* UHalloramaWorldStateSubsystem::GetDefinition(FName Key) const
{
	return Definitions.Find(Key);
}

TArray<FName> UHalloramaWorldStateSubsystem::GetAllVarKeys() const
{
	TSet<FName> AllSet;
	for (const TPair<FName, FHalloramaVarDefinition>& Pair : Definitions) AllSet.Add(Pair.Key);
	for (const TPair<FName, uint8>& Pair : Values) AllSet.Add(Pair.Key);
	TArray<FName> Keys = AllSet.Array();
	Keys.Sort(FNameLexicalLess());
	return Keys;
}

TMap<FName, uint8> UHalloramaWorldStateSubsystem::ExportDeltaState() const
{
	TMap<FName, uint8> Delta;
	for (const TPair<FName, uint8>& Pair : Values)
	{
		if (Pair.Value != 0)
		{
			Delta.Add(Pair.Key, Pair.Value);
		}
	}
	return Delta;
}

void UHalloramaWorldStateSubsystem::ApplySnapshotForLoad(
	const TMap<FName, uint8>& DeltaState,
	const FString& Reason
)
{
	TSet<FName> AllKeys;
	for (const FName& K : GetAllVarKeys()) AllKeys.Add(K);
	for (const TPair<FName, uint8>& Pair : DeltaState) AllKeys.Add(Pair.Key);

	for (const FName& Key : AllKeys)
	{
		const FHalloramaVarDefinition* Def = Definitions.Find(Key);
		const uint8 DefaultVal = Def ? Def->DefaultValue : 0;
		const uint8 TargetValue = DeltaState.Contains(Key) ? DeltaState[Key] : DefaultVal;
		SetVar(Key, TargetValue, Reason, /*bBypassLockForLoad=*/true);
	}
}

void UHalloramaWorldStateSubsystem::RebuildMirroredTagContainer()
{
	MirroredGameplayTags.Reset();
	for (const FName& TagName : OwnedTagNames)
	{
		// Safe mirror: never assert/warn on unregistered cartridge tags.
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TagName, /*ErrorIfNotFound=*/false);
		if (Tag.IsValid())
		{
			MirroredGameplayTags.AddTag(Tag);
		}
	}
}

bool UHalloramaWorldStateSubsystem::AddGameplayTag(FName TagName, const FString& Reason)
{
	if (!IsValidDynamicTagName(TagName) || OwnedTagNames.Contains(TagName))
	{
		return false;
	}
	OwnedTagNames.Add(TagName);
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TagName, false);
	if (Tag.IsValid())
	{
		MirroredGameplayTags.AddTag(Tag);
	}
	if (TraceLogger.IsValid())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("tag"), TagName.ToString());
		Payload->SetBoolField(TEXT("added"), true);
		Payload->SetStringField(TEXT("reason"), Reason);
		TraceLogger->LogEvent(TEXT("gameplay_tag_changed"), Payload);
	}
	TagChangedDelegate.Broadcast(TagName, true);
	return true;
}

bool UHalloramaWorldStateSubsystem::AddGameplayTag(FGameplayTag Tag, const FString& Reason)
{
	return Tag.IsValid() ? AddGameplayTag(Tag.GetTagName(), Reason) : false;
}

bool UHalloramaWorldStateSubsystem::RemoveGameplayTag(FName TagName, const FString& Reason)
{
	if (!OwnedTagNames.Remove(TagName))
	{
		return false;
	}
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TagName, false);
	if (Tag.IsValid())
	{
		MirroredGameplayTags.RemoveTag(Tag);
	}
	if (TraceLogger.IsValid())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("tag"), TagName.ToString());
		Payload->SetBoolField(TEXT("added"), false);
		Payload->SetStringField(TEXT("reason"), Reason);
		TraceLogger->LogEvent(TEXT("gameplay_tag_changed"), Payload);
	}
	TagChangedDelegate.Broadcast(TagName, false);
	return true;
}

bool UHalloramaWorldStateSubsystem::RemoveGameplayTag(FGameplayTag Tag, const FString& Reason)
{
	return Tag.IsValid() ? RemoveGameplayTag(Tag.GetTagName(), Reason) : false;
}

bool UHalloramaWorldStateSubsystem::HasGameplayTag(FName TagName) const
{
	return OwnedTagNames.Contains(TagName);
}

bool UHalloramaWorldStateSubsystem::HasGameplayTag(FGameplayTag Tag) const
{
	return Tag.IsValid() && OwnedTagNames.Contains(Tag.GetTagName());
}

void UHalloramaWorldStateSubsystem::ApplyGameplayTagsForLoad(const TSet<FName>& LoadedTagNames, const FString& Reason)
{
	TArray<FName> ToRemove;
	for (const FName& Existing : OwnedTagNames)
	{
		if (!LoadedTagNames.Contains(Existing))
		{
			ToRemove.Add(Existing);
		}
	}
	for (const FName& R : ToRemove)
	{
		RemoveGameplayTag(R, Reason);
	}
	for (const FName& A : LoadedTagNames)
	{
		if (!OwnedTagNames.Contains(A))
		{
			AddGameplayTag(A, Reason);
		}
	}
}

FDelegateHandle UHalloramaWorldStateSubsystem::SubscribeTagChanged(FOnHalloramaGameplayTagChanged::FDelegate Delegate)
{
	return TagChangedDelegate.Add(MoveTemp(Delegate));
}

void UHalloramaWorldStateSubsystem::UnsubscribeTagChanged(FDelegateHandle Handle)
{
	TagChangedDelegate.Remove(Handle);
}

FDelegateHandle UHalloramaWorldStateSubsystem::SubscribeVar(
	FName Key,
	FOnHalloramaVarChanged::FDelegate Delegate
)
{
	return KeySubscribers.FindOrAdd(Key).Add(MoveTemp(Delegate));
}

void UHalloramaWorldStateSubsystem::UnsubscribeVar(FName Key, FDelegateHandle Handle)
{
	if (FOnHalloramaVarChanged* Delegate = KeySubscribers.Find(Key))
	{
		Delegate->Remove(Handle);
	}
}

FDelegateHandle UHalloramaWorldStateSubsystem::SubscribeAnyVar(FOnHalloramaVarChanged::FDelegate Delegate)
{
	return AnyVarChanged.Add(MoveTemp(Delegate));
}

void UHalloramaWorldStateSubsystem::UnsubscribeAnyVar(FDelegateHandle Handle)
{
	AnyVarChanged.Remove(Handle);
}

FString UHalloramaWorldStateSubsystem::FormatDeltaSummary() const
{
	TArray<FString> Parts;
	TArray<FName> Keys = GetAllVarKeys();
	for (const FName& Key : Keys)
	{
		const uint8 Val = GetVar(Key);
		if (Val != 0)
		{
			Parts.Add(FString::Printf(TEXT("%s=%u"), *Key.ToString(), Val));
		}
	}
	return Parts.Num() > 0 ? FString::Join(Parts, TEXT(", ")) : TEXT("(all default 0)");
}
