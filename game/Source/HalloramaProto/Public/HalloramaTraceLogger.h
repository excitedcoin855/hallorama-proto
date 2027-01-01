#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/CriticalSection.h"

/**
 * Thread-safe JSONL runtime trace logger writing to <RepoRoot>/logs/runtime.jsonl by default.
 */
class HALLORAMAPROTO_API FHalloramaTraceLogger
{
public:
	explicit FHalloramaTraceLogger(const FString& InLogFilePath = FString());

	static TSharedRef<FHalloramaTraceLogger> GetDefault();

	void SetLogFilePath(const FString& InLogFilePath);
	FString GetLogFilePath() const { return LogFilePath; }

	void LogEvent(const FString& EventName, const TSharedPtr<FJsonObject>& Data = nullptr);

private:
	FString LogFilePath;
	mutable FCriticalSection WriteMutex;
};
