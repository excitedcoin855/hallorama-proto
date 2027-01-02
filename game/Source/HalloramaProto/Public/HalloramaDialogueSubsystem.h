#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HalloramaTypes.h"
#include "HalloramaDialogueSubsystem.generated.h"

class UHalloramaWorldStateSubsystem;
class UHalloramaSignalBusSubsystem;
class SHalloramaDialogueWidget;

struct HALLORAMAPROTO_API FHalloramaStatRequirement
{
	FName StatName;
	FString Op;
	float Value = 0.0f;
	bool Evaluate(float Current) const;
};

struct HALLORAMAPROTO_API FHalloramaDialogueChoiceDef
{
	FString ChoiceId;
	FString Label;
	FString NextNodeId;
	TArray<FHalloramaVarCondition> Requires;
	TArray<FName> RequiredTags;
	TArray<FName> BlockedByTags;
	TArray<FHalloramaStatRequirement> RequiredStats;
	TArray<TPair<FName, uint8>> Effects;
	TArray<FName> GrantsTags;
	TArray<FName> RemovesTags;
	TArray<FString> EmitsSignals;
};

struct HALLORAMAPROTO_API FHalloramaDialogueNodeDef
{
	FString NodeId;
	FString Speaker;
	FString Text;
	bool bHasCondition = false;
	FHalloramaVarCondition Condition;
	bool bSkipIfAbsent = false;
	TArray<FString> RequiredEntities;
	TArray<TPair<FName, uint8>> Effects;
	TArray<FString> EmitsSignals;
	TArray<FHalloramaDialogueChoiceDef> Choices;
};

struct HALLORAMAPROTO_API FHalloramaDialogueTreeDef
{
	FString TreeId;
	FString SpeakerEntityId;
	FString StartNodeId;
	TMap<FString, FHalloramaDialogueNodeDef> Nodes;
};

struct HALLORAMAPROTO_API FHalloramaDialogueChoiceView
{
	FString ChoiceId;
	FString Label;
	bool bUnlocked = true;
	FString LockedReason;
};

struct HALLORAMAPROTO_API FHalloramaDialogueViewModel
{
	FString TreeId;
	FString NodeId;
	FString Speaker;
	FString Text;
	TArray<FHalloramaDialogueChoiceView> Choices;
};

DECLARE_DELEGATE_OneParam(FOnHalloramaDialogueChoiceClicked, int32 /*ChoiceIndex*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnHalloramaDialogueStateChanged, bool /*bActive*/, const FHalloramaDialogueViewModel& /*View*/);

/**
 * Data-driven Dialogue Wheel subsystem + pure-Slate SHalloramaDialogueWidget (-NullRHI safe).
 * Zero Tick polling. Filters choices by WorldState vars, dynamic tags, and entity stats.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaDialogueSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void SetDependenciesForTest(UHalloramaWorldStateSubsystem* InWS, UHalloramaSignalBusSubsystem* InSB = nullptr);
	bool LoadDialogueTreesFromDir(const FString& Dir, FString& OutError);
	void SetEntityStatsOverride(const FString& EntityId, const TMap<FName, float>& Stats);
	void SetEntityAbsentOverride(const FString& EntityId, bool bAbsent);

	bool StartDialogue(const FString& TreeId, FString& OutError);
	bool SelectChoice(int32 ChoiceIndex, FString& OutError);
	void CloseDialogue();

	bool IsDialogueActive() const { return bActive; }
	const FHalloramaDialogueViewModel& GetCurrentView() const { return CurrentView; }

	FOnHalloramaDialogueStateChanged OnDialogueStateChanged;

private:
	UHalloramaWorldStateSubsystem* ResolveWS() const;
	UHalloramaSignalBusSubsystem* ResolveSB() const;
	bool IsNodeAvailable(const FHalloramaDialogueNodeDef& Node) const;
	FHalloramaDialogueViewModel BuildViewModel(const FHalloramaDialogueTreeDef& Tree, const FHalloramaDialogueNodeDef& Node) const;
	void EnterNode(const FHalloramaDialogueTreeDef& Tree, const FString& NodeId);

	TMap<FString, FHalloramaDialogueTreeDef> Trees;
	TMap<FString, TMap<FName, float>> EntityStatsMap;
	TSet<FString> AbsentEntities;

	bool bActive = false;
	FString ActiveTreeId;
	FString ActiveNodeId;
	FHalloramaDialogueViewModel CurrentView;
	TSharedPtr<SHalloramaDialogueWidget> Widget;

	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WSOverride;
	TWeakObjectPtr<UHalloramaSignalBusSubsystem> SBOverride;
};
