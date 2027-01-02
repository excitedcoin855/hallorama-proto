#include "HalloramaHUDSubsystem.h"
#include "SHalloramaGameplayHUD.h"
#include "HalloramaCutsceneSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaDevBarSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"

void UHalloramaHUDSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHalloramaDeadlineSubsystem>();
	Collection.InitializeDependency<UHalloramaCutsceneSubsystem>();
	Collection.InitializeDependency<UHalloramaSaveSubsystem>();
	Collection.InitializeDependency<UHalloramaSkyWarpSubsystem>();
	Collection.InitializeDependency<UHalloramaDevBarSubsystem>();

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UHalloramaDeadlineSubsystem* DL = GI->GetSubsystem<UHalloramaDeadlineSubsystem>())
		{
			DeadlineHandle = DL->OnDeadlineStateChanged.AddUObject(this, &UHalloramaHUDSubsystem::HandleDeadlineChanged);
		}
		if (UHalloramaCutsceneSubsystem* CS = GI->GetSubsystem<UHalloramaCutsceneSubsystem>())
		{
			DialogueFiredHandle = CS->OnDialogueCueFired.AddUObject(this, &UHalloramaHUDSubsystem::HandleDialogueFired);
			DialogueEndedHandle = CS->OnDialogueCueEnded.AddUObject(this, &UHalloramaHUDSubsystem::HandleDialogueEnded);
			DuckHandle = CS->OnMusicDuckChanged.AddUObject(this, &UHalloramaHUDSubsystem::HandleMusicDuckChanged);
			CutsceneHandle = CS->OnCutsceneStateChanged.AddUObject(this, &UHalloramaHUDSubsystem::HandleCutsceneStateChanged);
		}
		if (UHalloramaSaveSubsystem* SS = GI->GetSubsystem<UHalloramaSaveSubsystem>())
		{
			SaveHandle = SS->OnSaveEvent.AddUObject(this, &UHalloramaHUDSubsystem::HandleSaveEvent);
		}
		if (UHalloramaSkyWarpSubsystem* SW = GI->GetSubsystem<UHalloramaSkyWarpSubsystem>())
		{
			WarpHandle = SW->OnWarpCurtainChanged.AddUObject(this, &UHalloramaHUDSubsystem::HandleWarpCurtainChanged);
		}
		if (UHalloramaDevBarSubsystem* DB = GI->GetSubsystem<UHalloramaDevBarSubsystem>())
		{
			if (UHalloramaFogControllerComponent* FC = DB->GetFogController())
			{
				FogHandle = FC->OnFogMoodChanged.AddUObject(this, &UHalloramaHUDSubsystem::HandleFogChanged);
			}
		}
	}

	if (!IsRunningCommandlet() && !IsRunningDedicatedServer() && GEngine && GEngine->GameViewport)
	{
		HudWidget = SNew(SHalloramaGameplayHUD);
		GEngine->GameViewport->AddViewportWidgetContent(HudWidget.ToSharedRef(), 50);
		HudWidget->SetDistrictBadge(LastDistrictBadge);
	}
}

void UHalloramaHUDSubsystem::Deinitialize()
{
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(ToastTimerHandle);
	}
	if (HudWidget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(HudWidget.ToSharedRef());
		HudWidget.Reset();
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UHalloramaDeadlineSubsystem* DL = GI->GetSubsystem<UHalloramaDeadlineSubsystem>())
		{
			DL->OnDeadlineStateChanged.Remove(DeadlineHandle);
		}
		if (UHalloramaCutsceneSubsystem* CS = GI->GetSubsystem<UHalloramaCutsceneSubsystem>())
		{
			CS->OnDialogueCueFired.Remove(DialogueFiredHandle);
			CS->OnDialogueCueEnded.Remove(DialogueEndedHandle);
			CS->OnMusicDuckChanged.Remove(DuckHandle);
			CS->OnCutsceneStateChanged.Remove(CutsceneHandle);
		}
		if (UHalloramaSaveSubsystem* SS = GI->GetSubsystem<UHalloramaSaveSubsystem>())
		{
			SS->OnSaveEvent.Remove(SaveHandle);
		}
		if (UHalloramaSkyWarpSubsystem* SW = GI->GetSubsystem<UHalloramaSkyWarpSubsystem>())
		{
			SW->OnWarpCurtainChanged.Remove(WarpHandle);
		}
		if (UHalloramaDevBarSubsystem* DB = GI->GetSubsystem<UHalloramaDevBarSubsystem>())
		{
			if (UHalloramaFogControllerComponent* FC = DB->GetFogController())
			{
				FC->OnFogMoodChanged.Remove(FogHandle);
			}
		}
	}
	Super::Deinitialize();
}

void UHalloramaHUDSubsystem::SetDistrictInfo(const FString& DistrictId, EHalloramaFogMood FogMood)
{
	CurrentDistrictId = DistrictId;
	LastDistrictBadge = FString::Printf(TEXT("%s | %s"), *DistrictId, *HalloramaStringUtil::FogMoodToString(FogMood));
	if (HudWidget.IsValid())
	{
		HudWidget->SetDistrictBadge(LastDistrictBadge);
	}
}

void UHalloramaHUDSubsystem::HandleFogChanged(EHalloramaFogMood NewMood, bool)
{
	SetDistrictInfo(CurrentDistrictId, NewMood);
}

void UHalloramaHUDSubsystem::SetInteractPrompt(const FString& PromptText)
{
	LastInteractPrompt = PromptText;
	if (HudWidget.IsValid())
	{
		HudWidget->SetInteractPrompt(PromptText);
	}
}

void UHalloramaHUDSubsystem::ShowToast(const FString& Message, float DurationSec)
{
	LastToastText = Message;
	if (HudWidget.IsValid())
	{
		HudWidget->SetToastMessage(Message);
	}
	if (!IsRunningCommandlet() && !IsRunningDedicatedServer() && GEngine && GEngine->GameViewport)
	{
		if (UWorld* W = GetWorld())
		{
			W->GetTimerManager().SetTimer(ToastTimerHandle, this, &UHalloramaHUDSubsystem::ClearToast, DurationSec, false);
		}
	}
}

void UHalloramaHUDSubsystem::ClearToast()
{
	LastToastText.Empty();
	if (HudWidget.IsValid())
	{
		HudWidget->SetToastMessage(FString());
	}
}

void UHalloramaHUDSubsystem::HandleDeadlineChanged(const FString& DeadlineId, bool bActive, double RemainingSec, bool bPaused, EHalloramaDifficultyMode Mode)
{
	bLastDeadlineActive = bActive;
	LastDeadlineSec = RemainingSec;
	if (!HudWidget.IsValid()) return;
	if (!bActive)
	{
		HudWidget->SetDeadlineDisplay(false, FString(), 0.0f, FString());
		return;
	}
	double Total = 180.0;
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UHalloramaDeadlineSubsystem* DL = GI->GetSubsystem<UHalloramaDeadlineSubsystem>())
		{
			if (const FHalloramaDeadlineDefinition* Def = DL->GetDefinition(DeadlineId))
			{
				Total = FMath::Max(1.0, Def->DurationSec);
			}
		}
	}
	const int32 Mins = FMath::FloorToInt(RemainingSec / 60.0);
	const double Secs = FMath::Fmod(RemainingSec, 60.0);
	const FString Text = FString::Printf(TEXT("T_m  %02d:%04.1f"), Mins, Secs);
	FString Badge;
	if (bPaused) Badge = TEXT("PAUSED");
	else if (Mode == EHalloramaDifficultyMode::Relaxed) Badge = TEXT("RELAXED 1.5x");
	else if (Mode == EHalloramaDifficultyMode::NoFail) Badge = TEXT("NO-FAIL");
	HudWidget->SetDeadlineDisplay(true, Text, static_cast<float>(RemainingSec / Total), Badge);
}

void UHalloramaHUDSubsystem::HandleDialogueFired(const FString&, const FString& Speaker, const FString& Text)
{
	LastSubtitleSpeaker = Speaker;
	LastSubtitleText = Text;
	if (HudWidget.IsValid())
	{
		HudWidget->SetSubtitleDisplay(true, Speaker, Text, bLastAutoDuck);
	}
}

void UHalloramaHUDSubsystem::HandleDialogueEnded(const FString&)
{
	LastSubtitleSpeaker.Empty();
	LastSubtitleText.Empty();
	if (HudWidget.IsValid())
	{
		HudWidget->SetSubtitleDisplay(false, FString(), FString(), false);
	}
}

void UHalloramaHUDSubsystem::HandleMusicDuckChanged(bool bDucked)
{
	bLastAutoDuck = bDucked;
	if (HudWidget.IsValid() && !LastSubtitleText.IsEmpty())
	{
		HudWidget->SetSubtitleDisplay(true, LastSubtitleSpeaker, LastSubtitleText, bLastAutoDuck);
	}
}

void UHalloramaHUDSubsystem::HandleCutsceneStateChanged(const FString&, bool bPlaying, double, bool)
{
	if (!bPlaying)
	{
		LastSubtitleSpeaker.Empty();
		LastSubtitleText.Empty();
		bLastAutoDuck = false;
		if (HudWidget.IsValid())
		{
			HudWidget->SetSubtitleDisplay(false, FString(), FString(), false);
		}
	}
}

void UHalloramaHUDSubsystem::HandleSaveEvent(const FString&, int32, bool, const FString& Message)
{
	ShowToast(Message);
}

void UHalloramaHUDSubsystem::HandleWarpCurtainChanged(float Alpha, EHalloramaWarpPhase)
{
	LastCurtainAlpha = Alpha;
	if (HudWidget.IsValid())
	{
		HudWidget->SetCurtainAlpha(Alpha);
	}
}

void UHalloramaHUDSubsystem::SetResourceBars(float Stamina, float MaxStamina, float Focus, float MaxFocus)
{
	LastStaminaFrac = MaxStamina > 0.0f ? FMath::Clamp(Stamina / MaxStamina, 0.0f, 1.0f) : 0.0f;
	LastFocusFrac = MaxFocus > 0.0f ? FMath::Clamp(Focus / MaxFocus, 0.0f, 1.0f) : 0.0f;
	if (HudWidget.IsValid())
	{
		HudWidget->SetResourceBars(LastStaminaFrac, LastFocusFrac);
	}
}

void UHalloramaHUDSubsystem::SetAlertStatusText(const FString& AlertText)
{
	LastAlertStatus = AlertText;
	if (HudWidget.IsValid())
	{
		HudWidget->SetAlertStatus(AlertText);
	}
}

void UHalloramaHUDSubsystem::SetActiveTagPill(const FString& TagText)
{
	LastTagPill = TagText;
	if (HudWidget.IsValid())
	{
		HudWidget->SetActiveTagPill(TagText);
	}
}
