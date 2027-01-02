#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaProtoModule.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void UHalloramaSignalBusSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TraceLogger = FHalloramaTraceLogger::GetDefault();
	FString Err;
	if (!LoadSignalsFromDir(HalloramaRepoPaths::GetSignalsDir(), Err))
	{
		UE_LOG(LogHallorama, Warning, TEXT("SignalBus load warning: %s"), *Err);
	}
}

void UHalloramaSignalBusSubsystem::Deinitialize()
{
	SignalSubscribers.Empty();
	AnySignalEmitted.Clear();
	Super::Deinitialize();
}

void UHalloramaSignalBusSubsystem::SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger)
{
	TraceLogger = InLogger.IsValid() ? InLogger : FHalloramaTraceLogger::GetDefault();
}

bool UHalloramaSignalBusSubsystem::LoadSignalsFromDir(const FString& SignalsDir, FString& OutError)
{
	DeclaredSignalIds.Empty();
	if (!IFileManager::Get().DirectoryExists(*SignalsDir))
	{
		return true;
	}
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(SignalsDir, TEXT("*.json")), true, false);
	Files.Sort();
	for (const FString& FileName : Files)
	{
		const FString FullPath = FPaths::Combine(SignalsDir, FileName);
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *FullPath))
		{
			OutError = FString::Printf(TEXT("Failed reading signal file: %s"), *FullPath);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("Invalid JSON in signal file: %s"), *FullPath);
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* ArrPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("signals"), ArrPtr) && ArrPtr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *ArrPtr)
			{
				if (Val.IsValid() && Val->Type == EJson::Object)
				{
					FString SigId;
					if (Val->AsObject()->TryGetStringField(TEXT("signal_id"), SigId) && !SigId.IsEmpty())
					{
						DeclaredSignalIds.Add(SigId);
					}
				}
			}
		}
	}
	return true;
}

void UHalloramaSignalBusSubsystem::EmitSignal(
	const FString& SignalId,
	const FString& Source,
	const FString& PayloadJson
)
{
	if (SignalId.IsEmpty())
	{
		return;
	}
	int32& Count = EmitCounts.FindOrAdd(SignalId);
	++Count;

	if (TraceLogger.IsValid())
	{
		TSharedPtr<FJsonObject> LogPayload = MakeShared<FJsonObject>();
		LogPayload->SetStringField(TEXT("signal_id"), SignalId);
		LogPayload->SetStringField(TEXT("source"), Source);
		LogPayload->SetNumberField(TEXT("emit_count"), Count);
		if (!PayloadJson.IsEmpty())
		{
			LogPayload->SetStringField(TEXT("payload"), PayloadJson);
		}
		TraceLogger->LogEvent(TEXT("signal_emitted"), LogPayload);
	}

	if (FOnHalloramaSignalEmitted* Sub = SignalSubscribers.Find(SignalId))
	{
		Sub->Broadcast(SignalId, Source, PayloadJson);
	}
	AnySignalEmitted.Broadcast(SignalId, Source, PayloadJson);
}

FDelegateHandle UHalloramaSignalBusSubsystem::SubscribeSignal(
	const FString& SignalId,
	FOnHalloramaSignalEmitted::FDelegate Delegate
)
{
	return SignalSubscribers.FindOrAdd(SignalId).Add(MoveTemp(Delegate));
}

void UHalloramaSignalBusSubsystem::UnsubscribeSignal(const FString& SignalId, FDelegateHandle Handle)
{
	if (FOnHalloramaSignalEmitted* Sub = SignalSubscribers.Find(SignalId))
	{
		Sub->Remove(Handle);
	}
}

FDelegateHandle UHalloramaSignalBusSubsystem::SubscribeAnySignal(FOnHalloramaSignalEmitted::FDelegate Delegate)
{
	return AnySignalEmitted.Add(MoveTemp(Delegate));
}

void UHalloramaSignalBusSubsystem::UnsubscribeAnySignal(FDelegateHandle Handle)
{
	AnySignalEmitted.Remove(Handle);
}

int32 UHalloramaSignalBusSubsystem::GetSignalEmitCount(const FString& SignalId) const
{
	const int32* Found = EmitCounts.Find(SignalId);
	return Found ? *Found : 0;
}
