#include "HalloramaDevBarSubsystem.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "SHalloramaDevBar.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"

class FHalloramaDevBarInputProcessor : public IInputProcessor
{
public:
	explicit FHalloramaDevBarInputProcessor(UHalloramaDevBarSubsystem* InOwner)
		: Owner(InOwner)
	{
	}

	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}

	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
	{
		if (InKeyEvent.GetKey() == EKeys::F1 && !InKeyEvent.IsRepeat())
		{
			if (UHalloramaDevBarSubsystem* Subsystem = Owner.Get())
			{
				Subsystem->ToggleDevBar();
				return true;
			}
		}
		return false;
	}

private:
	TWeakObjectPtr<UHalloramaDevBarSubsystem> Owner;
};

void UHalloramaDevBarSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHalloramaWorldStateSubsystem>();
	Collection.InitializeDependency<UHalloramaSaveSubsystem>();

	if (IsRunningCommandlet() || IsRunningDedicatedServer())
	{
		return;
	}

	UGameInstance* GI = GetGameInstance();
	UHalloramaWorldStateSubsystem* WS = GI ? GI->GetSubsystem<UHalloramaWorldStateSubsystem>() : nullptr;
	UHalloramaSaveSubsystem* SS = GI ? GI->GetSubsystem<UHalloramaSaveSubsystem>() : nullptr;

	if (GI && GI->GetWorld())
	{
		RuntimeHostActor = GI->GetWorld()->SpawnActor<AActor>();
		if (RuntimeHostActor)
		{
			FogController = NewObject<UHalloramaFogControllerComponent>(RuntimeHostActor);
			FogController->RegisterComponent();
			FogController->InitializeController(WS, SS ? SS->GetCurrentDistrictId() : TEXT("D01"));
			if (SS)
			{
				SS->SetFogController(FogController);
			}
			FogHandle = FogController->OnFogMoodChanged.AddUObject(this, &UHalloramaDevBarSubsystem::HandleFogEvent);
		}
	}

	if (WS)
	{
		AnyVarHandle = WS->SubscribeAnyVar(
			FOnHalloramaVarChanged::FDelegate::CreateUObject(this, &UHalloramaDevBarSubsystem::HandleStateEvent)
		);
	}

	if (FSlateApplication::IsInitialized() && GEngine && GEngine->GameViewport)
	{
		InputProcessor = MakeShared<FHalloramaDevBarInputProcessor>(this);
		FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor);
	}
}

void UHalloramaDevBarSubsystem::Deinitialize()
{
	if (InputProcessor.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(InputProcessor);
		InputProcessor.Reset();
	}

	if (DevBarWidget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(DevBarWidget.ToSharedRef());
		DevBarWidget.Reset();
	}
	if (bIsVisible)
	{
		bIsVisible = false;
		OnDevBarVisibilityChanged.Broadcast(false);
	}

	if (FogController && FogHandle.IsValid())
	{
		FogController->OnFogMoodChanged.Remove(FogHandle);
		FogHandle.Reset();
	}

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UHalloramaWorldStateSubsystem* WS = GI->GetSubsystem<UHalloramaWorldStateSubsystem>())
		{
			if (AnyVarHandle.IsValid())
			{
				WS->UnsubscribeAnyVar(AnyVarHandle);
				AnyVarHandle.Reset();
			}
		}
	}

	Super::Deinitialize();
}

void UHalloramaDevBarSubsystem::EnsureWidgetCreated()
{
	if (DevBarWidget.IsValid() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	UGameInstance* GI = GetGameInstance();
	DevBarWidget = SNew(SHalloramaDevBar)
		.WorldState(GI ? GI->GetSubsystem<UHalloramaWorldStateSubsystem>() : nullptr)
		.SaveSubsystem(GI ? GI->GetSubsystem<UHalloramaSaveSubsystem>() : nullptr)
		.FogController(FogController.Get());
}

void UHalloramaDevBarSubsystem::ToggleDevBar()
{
	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	EnsureWidgetCreated();
	if (!DevBarWidget.IsValid())
	{
		return;
	}

	if (bIsVisible)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(DevBarWidget.ToSharedRef());
		bIsVisible = false;
		OnDevBarVisibilityChanged.Broadcast(false);
	}
	else
	{
		GEngine->GameViewport->AddViewportWidgetContent(DevBarWidget.ToSharedRef(), 100);
		DevBarWidget->RefreshStatus();
		DevBarWidget->FocusInput();
		bIsVisible = true;
		OnDevBarVisibilityChanged.Broadcast(true);
	}
}

void UHalloramaDevBarSubsystem::HandleStateEvent(FName, uint8, uint8, const FString&)
{
	if (bIsVisible && DevBarWidget.IsValid())
	{
		DevBarWidget->RefreshStatus();
	}
}

void UHalloramaDevBarSubsystem::HandleFogEvent(EHalloramaFogMood, bool)
{
	if (bIsVisible && DevBarWidget.IsValid())
	{
		DevBarWidget->RefreshStatus();
	}
}
