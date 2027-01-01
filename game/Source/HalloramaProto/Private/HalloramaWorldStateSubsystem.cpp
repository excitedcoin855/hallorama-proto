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
	Super::Deinitialize();
}

void UHalloramaWorldStateSubsystem::SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger)
{
	TraceLogger = InLogger.IsValid() ? InLogger : FHalloramaTraceLogger::GetDefault();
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

	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*VarsObjPtr)->Values)
	{
		if (Pair.Key.Len() != 2 || !Pair.Value.IsValid() || Pair.Value->Type != EJson::Object)
		{
			OutError = FString::Printf(TEXT("Invalid variable entry: %s"), *Pair.Key);
			return false;
		}

		const TSharedPtr<FJsonObject> DefObj = Pair.Value->AsObject();
		FHalloramaVarDefinition Def;
		Def.Key = FName(*Pair.Key);
		Def.EntityId = DefObj->GetStringField(TEXT("id"));
		Def.Description = DefObj->GetStringField(TEXT("description"));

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
		if (TraceLogger.IsValid())
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("var"), Key.ToString());
			Payload->SetNumberField(TEXT("new"), NewValue);
			Payload->SetStringField(TEXT("result"), TEXT("unknown_key"));
			Payload->SetStringField(TEXT("reason"), Reason);
			TraceLogger->LogEvent(TEXT("world_var_rejected"), Payload);
		}
		return EHalloramaSetResult::UnknownKey;
	}

	const uint8 OldValue = Values.FindRef(Key);
	if (NewValue == OldValue)
	{
		return EHalloramaSetResult::NoChange;
	}

	if (!bBypassLockForLoad && Def->Persistence == EHalloramaPersistence::Locked && OldValue != Def->DefaultValue)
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
	return Definitions.Contains(Key);
}

const FHalloramaVarDefinition* UHalloramaWorldStateSubsystem::GetDefinition(FName Key) const
{
	return Definitions.Find(Key);
}

TArray<FName> UHalloramaWorldStateSubsystem::GetAllVarKeys() const
{
	TArray<FName> Keys;
	Definitions.GetKeys(Keys);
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
	// Apply exact target value per declared var so unchanged keys fire zero subscribers.
	for (const FName& Key : GetAllVarKeys())
	{
		const FHalloramaVarDefinition& Def = Definitions[Key];
		const uint8 TargetValue = DeltaState.Contains(Key) ? DeltaState[Key] : Def.DefaultValue;
		SetVar(Key, TargetValue, Reason, /*bBypassLockForLoad=*/true);
	}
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
