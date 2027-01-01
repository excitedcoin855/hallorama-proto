#include "HalloramaTraceLogger.h"
#include "HalloramaTypes.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FHalloramaTraceLogger::FHalloramaTraceLogger(const FString& InLogFilePath)
{
	LogFilePath = InLogFilePath.IsEmpty()
		? HalloramaRepoPaths::GetRuntimeLogPath()
		: FPaths::ConvertRelativePathToFull(InLogFilePath);
}

TSharedRef<FHalloramaTraceLogger> FHalloramaTraceLogger::GetDefault()
{
	static TSharedRef<FHalloramaTraceLogger> Instance = MakeShared<FHalloramaTraceLogger>();
	return Instance;
}

void FHalloramaTraceLogger::SetLogFilePath(const FString& InLogFilePath)
{
	FScopeLock Lock(&WriteMutex);
	LogFilePath = FPaths::ConvertRelativePathToFull(InLogFilePath);
}

void FHalloramaTraceLogger::LogEvent(const FString& EventName, const TSharedPtr<FJsonObject>& Data)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("ts_utc"), HalloramaStringUtil::GetUtcIso8601());
	Root->SetStringField(TEXT("event"), EventName);
	if (Data.IsValid())
	{
		Root->SetObjectField(TEXT("data"), Data.ToSharedRef());
	}
	else
	{
		Root->SetObjectField(TEXT("data"), MakeShared<FJsonObject>());
	}

	FString Line;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
	FJsonSerializer::Serialize(Root, Writer);
	Line += TEXT("\n");

	FScopeLock Lock(&WriteMutex);
	const FString Dir = FPaths::GetPath(LogFilePath);
	IFileManager::Get().MakeDirectory(*Dir, true);
	FFileHelper::SaveStringToFile(
		Line,
		*LogFilePath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(),
		FILEWRITE_Append
	);
}
