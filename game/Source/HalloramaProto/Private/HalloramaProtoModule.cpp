#include "HalloramaProtoModule.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "HAL/IConsoleManager.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaDevBarSubsystem.h"
#include "HalloramaDevCommandRouter.h"
#include "HalloramaTraceLogger.h"

DEFINE_LOG_CATEGORY(LogHallorama);

static IConsoleCommand* GHalloramaConsoleCmd = nullptr;

static void ExecuteHalloramaConsoleCommand(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		UE_LOG(LogHallorama, Warning, TEXT("No active UWorld for 'hallorama' command."));
		return;
	}
	UGameInstance* GI = World->GetGameInstance();
	if (!GI)
	{
		UE_LOG(LogHallorama, Warning, TEXT("No active UGameInstance for 'hallorama' command."));
		return;
	}

	const FString Combined = FString::Join(Args, TEXT(" "));
	UHalloramaWorldStateSubsystem* WS = GI->GetSubsystem<UHalloramaWorldStateSubsystem>();
	UHalloramaSaveSubsystem* SS = GI->GetSubsystem<UHalloramaSaveSubsystem>();
	UHalloramaDevBarSubsystem* DB = GI->GetSubsystem<UHalloramaDevBarSubsystem>();
	UHalloramaFogControllerComponent* FC = DB ? DB->GetFogController() : nullptr;

	FString Msg;
	const bool bOk = FHalloramaDevCommandRouter::Execute(
		Combined,
		WS,
		SS,
		FC,
		Msg,
		FHalloramaTraceLogger::GetDefault()
	);
	if (bOk)
	{
		UE_LOG(LogHallorama, Display, TEXT("[hallorama] %s"), *Msg);
	}
	else
	{
		UE_LOG(LogHallorama, Warning, TEXT("[hallorama] ERROR: %s"), *Msg);
	}
}

void FHalloramaProtoModule::StartupModule()
{
	UE_LOG(LogHallorama, Log, TEXT("HalloramaProto module started."));
	GHalloramaConsoleCmd = IConsoleManager::Get().RegisterConsoleCommand(
		TEXT("hallorama"),
		TEXT("Run a Hallorama Phase 1 dev command (e.g. hallorama AB=2, LA=1 | fog storm_amber | fog auto | quicksave | quickload 0)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ExecuteHalloramaConsoleCommand),
		ECVF_Default
	);
}

void FHalloramaProtoModule::ShutdownModule()
{
	if (GHalloramaConsoleCmd)
	{
		IConsoleManager::Get().UnregisterConsoleObject(GHalloramaConsoleCmd);
		GHalloramaConsoleCmd = nullptr;
	}
	UE_LOG(LogHallorama, Log, TEXT("HalloramaProto module shut down."));
}

IMPLEMENT_PRIMARY_GAME_MODULE(FHalloramaProtoModule, HalloramaProto, "HalloramaProto");
