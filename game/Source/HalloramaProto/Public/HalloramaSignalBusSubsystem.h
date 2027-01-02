#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HalloramaSignalBusSubsystem.generated.h"

class FHalloramaTraceLogger;

DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnHalloramaSignalEmitted,
	const FString& /*SignalId*/,
	const FString& /*Source*/,
	const FString& /*PayloadJson*/
);

/**
 * Global Signal Bus Portal runtime (ADR-006, zero Tick polling).
 * Cross-district missions, interactables, and cutscenes decouple via Emit/Listen portals.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaSignalBusSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger);

	/** Loads optional signals/*.json definitions one-way (clean no-op if dir missing/empty). */
	bool LoadSignalsFromDir(const FString& SignalsDir, FString& OutError);

	/** Broadcasts signal to targeted + wildcard subscribers and logs to logs/runtime.jsonl. */
	void EmitSignal(const FString& SignalId, const FString& Source, const FString& PayloadJson = TEXT(""));

	FDelegateHandle SubscribeSignal(const FString& SignalId, FOnHalloramaSignalEmitted::FDelegate Delegate);
	void UnsubscribeSignal(const FString& SignalId, FDelegateHandle Handle);

	FDelegateHandle SubscribeAnySignal(FOnHalloramaSignalEmitted::FDelegate Delegate);
	void UnsubscribeAnySignal(FDelegateHandle Handle);

	int32 GetSignalEmitCount(const FString& SignalId) const;
	bool IsSignalDeclared(const FString& SignalId) const { return DeclaredSignalIds.Contains(SignalId); }

private:
	TSet<FString> DeclaredSignalIds;
	TMap<FString, int32> EmitCounts;
	TMap<FString, FOnHalloramaSignalEmitted> SignalSubscribers;
	FOnHalloramaSignalEmitted AnySignalEmitted;
	TSharedPtr<FHalloramaTraceLogger> TraceLogger;
};
