#include "HalloramaDialogueSubsystem.h"
#include "SHalloramaDialogueWidget.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaProtoModule.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool FHalloramaStatRequirement::Evaluate(float Current) const
{
	if (Op == TEXT("==")) return FMath::IsNearlyEqual(Current, Value);
	if (Op == TEXT("!=")) return !FMath::IsNearlyEqual(Current, Value);
	if (Op == TEXT(">=")) return Current >= Value;
	if (Op == TEXT("<=")) return Current <= Value;
	if (Op == TEXT(">"))  return Current > Value;
	if (Op == TEXT("<"))  return Current < Value;
	return false;
}

void UHalloramaDialogueSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHalloramaWorldStateSubsystem>();
	Collection.InitializeDependency<UHalloramaSignalBusSubsystem>();

	FString Err;
	if (!LoadDialogueTreesFromDir(HalloramaRepoPaths::GetDialogueTreesDir(), Err))
	{
		UE_LOG(LogHallorama, Warning, TEXT("DialogueSubsystem load warning: %s"), *Err);
	}

	if (!IsRunningCommandlet() && !IsRunningDedicatedServer() && GEngine && GEngine->GameViewport)
	{
		Widget = SNew(SHalloramaDialogueWidget)
			.OnChoiceSelected_Lambda([this](int32 Idx) {
				FString Ignored;
				SelectChoice(Idx, Ignored);
			});
		GEngine->GameViewport->AddViewportWidgetContent(Widget.ToSharedRef(), 65);
	}
}

void UHalloramaDialogueSubsystem::Deinitialize()
{
	if (Widget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
		Widget.Reset();
	}
	OnDialogueStateChanged.Clear();
	Super::Deinitialize();
}

void UHalloramaDialogueSubsystem::SetDependenciesForTest(UHalloramaWorldStateSubsystem* InWS, UHalloramaSignalBusSubsystem* InSB)
{
	WSOverride = InWS;
	SBOverride = InSB;
}

void UHalloramaDialogueSubsystem::SetEntityStatsOverride(const FString& EntityId, const TMap<FName, float>& Stats)
{
	EntityStatsMap.Add(EntityId, Stats);
}

void UHalloramaDialogueSubsystem::SetEntityAbsentOverride(const FString& EntityId, bool bAbsent)
{
	if (bAbsent) AbsentEntities.Add(EntityId);
	else AbsentEntities.Remove(EntityId);
}

UHalloramaWorldStateSubsystem* UHalloramaDialogueSubsystem::ResolveWS() const
{
	if (UHalloramaWorldStateSubsystem* O = WSOverride.Get()) return O;
	if (UGameInstance* GI = GetGameInstance()) return GI->GetSubsystem<UHalloramaWorldStateSubsystem>();
	return nullptr;
}

UHalloramaSignalBusSubsystem* UHalloramaDialogueSubsystem::ResolveSB() const
{
	if (UHalloramaSignalBusSubsystem* O = SBOverride.Get()) return O;
	if (UGameInstance* GI = GetGameInstance()) return GI->GetSubsystem<UHalloramaSignalBusSubsystem>();
	return nullptr;
}

bool UHalloramaDialogueSubsystem::LoadDialogueTreesFromDir(const FString& Dir, FString& OutError)
{
	Trees.Empty();
	if (!IFileManager::Get().DirectoryExists(*Dir))
	{
		return true;
	}
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(Dir, TEXT("*.json")), true, false);
	Files.Sort();

	auto ReadTags = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, TArray<FName>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Obj->TryGetArrayField(Key, Arr) && Arr)
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr) if (V.IsValid() && V->Type == EJson::String) Out.Add(FName(*V->AsString()));
		}
	};
	auto ReadSignals = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, TArray<FString>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Obj->TryGetArrayField(Key, Arr) && Arr)
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr) if (V.IsValid() && V->Type == EJson::String) Out.Add(V->AsString());
		}
	};
	auto ReadEffects = [](const TSharedPtr<FJsonObject>& Obj, TArray<TPair<FName, uint8>>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Obj->TryGetArrayField(TEXT("effects"), Arr) && Arr)
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr)
			{
				if (!V.IsValid() || V->Type != EJson::Object) continue;
				const TSharedPtr<FJsonObject> EO = V->AsObject();
				Out.Add(TPair<FName, uint8>(FName(*EO->GetStringField(TEXT("var"))), static_cast<uint8>(FMath::RoundToInt(EO->GetNumberField(TEXT("set_value"))))));
			}
		}
	};

	for (const FString& FileName : Files)
	{
		const FString FullPath = FPaths::Combine(Dir, FileName);
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *FullPath))
		{
			OutError = FString::Printf(TEXT("Failed reading dialogue tree: %s"), *FullPath);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("Invalid dialogue tree JSON: %s"), *FullPath);
			return false;
		}

		FHalloramaDialogueTreeDef Tree;
		Tree.TreeId = Root->GetStringField(TEXT("tree_id"));
		Root->TryGetStringField(TEXT("speaker_entity_id"), Tree.SpeakerEntityId);
		Tree.StartNodeId = Root->GetStringField(TEXT("start_node_id"));

		const TArray<TSharedPtr<FJsonValue>>* NodesArr = nullptr;
		if (Root->TryGetArrayField(TEXT("nodes"), NodesArr) && NodesArr)
		{
			for (const TSharedPtr<FJsonValue>& NV : *NodesArr)
			{
				if (!NV.IsValid() || NV->Type != EJson::Object) continue;
				const TSharedPtr<FJsonObject> NO = NV->AsObject();
				FHalloramaDialogueNodeDef N;
				N.NodeId = NO->GetStringField(TEXT("node_id"));
				NO->TryGetStringField(TEXT("speaker"), N.Speaker);
				NO->TryGetStringField(TEXT("text"), N.Text);
				NO->TryGetBoolField(TEXT("skip_if_absent"), N.bSkipIfAbsent);
				ReadSignals(NO, TEXT("required_entities"), N.RequiredEntities);
				ReadSignals(NO, TEXT("emits_signals"), N.EmitsSignals);
				ReadEffects(NO, N.Effects);

				const TSharedPtr<FJsonObject>* CondPtr = nullptr;
				if (NO->TryGetObjectField(TEXT("condition"), CondPtr) && CondPtr)
				{
					N.bHasCondition = true;
					N.Condition.VarKey = FName(*(*CondPtr)->GetStringField(TEXT("var")));
					N.Condition.Op = (*CondPtr)->GetStringField(TEXT("op"));
					N.Condition.Value = static_cast<uint8>(FMath::RoundToInt((*CondPtr)->GetNumberField(TEXT("value"))));
				}

				const TArray<TSharedPtr<FJsonValue>>* ChoicesArr = nullptr;
				if (NO->TryGetArrayField(TEXT("choices"), ChoicesArr) && ChoicesArr)
				{
					for (const TSharedPtr<FJsonValue>& CV : *ChoicesArr)
					{
						if (!CV.IsValid() || CV->Type != EJson::Object) continue;
						const TSharedPtr<FJsonObject> CO = CV->AsObject();
						FHalloramaDialogueChoiceDef C;
						C.ChoiceId = CO->GetStringField(TEXT("choice_id"));
						C.Label = CO->GetStringField(TEXT("label"));
						CO->TryGetStringField(TEXT("next_node_id"), C.NextNodeId);
						ReadTags(CO, TEXT("required_tags"), C.RequiredTags);
						ReadTags(CO, TEXT("blocked_by_tags"), C.BlockedByTags);
						ReadTags(CO, TEXT("grants_tags"), C.GrantsTags);
						ReadTags(CO, TEXT("removes_tags"), C.RemovesTags);
						ReadSignals(CO, TEXT("emits_signals"), C.EmitsSignals);
						ReadEffects(CO, C.Effects);

						const TArray<TSharedPtr<FJsonValue>>* ReqPtr = nullptr;
						if (CO->TryGetArrayField(TEXT("requires"), ReqPtr) && ReqPtr)
						{
							for (const TSharedPtr<FJsonValue>& RV : *ReqPtr)
							{
								if (!RV.IsValid() || RV->Type != EJson::Object) continue;
								const TSharedPtr<FJsonObject> RO = RV->AsObject();
								FHalloramaVarCondition Cond;
								Cond.VarKey = FName(*RO->GetStringField(TEXT("var")));
								Cond.Op = RO->GetStringField(TEXT("op"));
								Cond.Value = static_cast<uint8>(FMath::RoundToInt(RO->GetNumberField(TEXT("value"))));
								C.Requires.Add(Cond);
							}
						}
						const TArray<TSharedPtr<FJsonValue>>* StatPtr = nullptr;
						if (CO->TryGetArrayField(TEXT("required_stats"), StatPtr) && StatPtr)
						{
							for (const TSharedPtr<FJsonValue>& SV : *StatPtr)
							{
								if (!SV.IsValid() || SV->Type != EJson::Object) continue;
								const TSharedPtr<FJsonObject> SO = SV->AsObject();
								FHalloramaStatRequirement SR;
								SR.StatName = FName(*SO->GetStringField(TEXT("stat")));
								SR.Op = SO->GetStringField(TEXT("op"));
								SR.Value = static_cast<float>(SO->GetNumberField(TEXT("value")));
								C.RequiredStats.Add(SR);
							}
						}
						N.Choices.Add(C);
					}
				}
				Tree.Nodes.Add(N.NodeId, N);
			}
		}
		Trees.Add(Tree.TreeId, Tree);
	}
	return true;
}

bool UHalloramaDialogueSubsystem::IsNodeAvailable(const FHalloramaDialogueNodeDef& Node) const
{
	if (Node.bHasCondition)
	{
		const UHalloramaWorldStateSubsystem* WS = ResolveWS();
		if (!WS || !Node.Condition.Evaluate(WS->GetVar(Node.Condition.VarKey)))
		{
			return false;
		}
	}
	if (Node.bSkipIfAbsent)
	{
		for (const FString& EntId : Node.RequiredEntities)
		{
			if (AbsentEntities.Contains(EntId))
			{
				return false;
			}
		}
	}
	return true;
}

FHalloramaDialogueViewModel UHalloramaDialogueSubsystem::BuildViewModel(const FHalloramaDialogueTreeDef& Tree, const FHalloramaDialogueNodeDef& Node) const
{
	FHalloramaDialogueViewModel VM;
	VM.TreeId = Tree.TreeId;
	VM.NodeId = Node.NodeId;
	VM.Speaker = Node.Speaker;
	VM.Text = Node.Text;

	const UHalloramaWorldStateSubsystem* WS = ResolveWS();
	const TMap<FName, float>* Stats = EntityStatsMap.Find(Tree.SpeakerEntityId);

	for (const FHalloramaDialogueChoiceDef& C : Node.Choices)
	{
		FHalloramaDialogueChoiceView CV;
		CV.ChoiceId = C.ChoiceId;
		CV.Label = C.Label;
		CV.bUnlocked = true;

		for (const FHalloramaVarCondition& Cond : C.Requires)
		{
			if (!WS || !Cond.Evaluate(WS->GetVar(Cond.VarKey)))
			{
				CV.bUnlocked = false;
				CV.LockedReason = FString::Printf(TEXT("Requires %s %s %u"), *Cond.VarKey.ToString(), *Cond.Op, Cond.Value);
				break;
			}
		}
		if (CV.bUnlocked && WS)
		{
			for (const FName& T : C.RequiredTags)
			{
				if (!WS->HasGameplayTag(T))
				{
					CV.bUnlocked = false;
					CV.LockedReason = FString::Printf(TEXT("Missing tag %s"), *T.ToString());
					break;
				}
			}
		}
		if (CV.bUnlocked && WS)
		{
			for (const FName& T : C.BlockedByTags)
			{
				if (WS->HasGameplayTag(T))
				{
					CV.bUnlocked = false;
					CV.LockedReason = FString::Printf(TEXT("Blocked by %s"), *T.ToString());
					break;
				}
			}
		}
		if (CV.bUnlocked)
		{
			for (const FHalloramaStatRequirement& SR : C.RequiredStats)
			{
				const float CurVal = (Stats && Stats->Contains(SR.StatName)) ? (*Stats)[SR.StatName] : 0.0f;
				if (!SR.Evaluate(CurVal))
				{
					CV.bUnlocked = false;
					CV.LockedReason = FString::Printf(TEXT("Requires %s %s %.0f"), *SR.StatName.ToString(), *SR.Op, SR.Value);
					break;
				}
			}
		}
		VM.Choices.Add(CV);
	}
	return VM;
}

void UHalloramaDialogueSubsystem::EnterNode(const FHalloramaDialogueTreeDef& Tree, const FString& NodeId)
{
	const FHalloramaDialogueNodeDef* Node = Tree.Nodes.Find(NodeId);
	if (!Node || !IsNodeAvailable(*Node))
	{
		CloseDialogue();
		return;
	}
	bActive = true;
	ActiveTreeId = Tree.TreeId;
	ActiveNodeId = NodeId;

	if (UHalloramaWorldStateSubsystem* WS = ResolveWS())
	{
		for (const TPair<FName, uint8>& Eff : Node->Effects)
		{
			WS->SetVar(Eff.Key, Eff.Value, FString::Printf(TEXT("dlg_node_%s"), *NodeId));
		}
	}
	if (UHalloramaSignalBusSubsystem* SB = ResolveSB())
	{
		for (const FString& Sig : Node->EmitsSignals)
		{
			SB->EmitSignal(Sig, Tree.TreeId);
		}
	}

	CurrentView = BuildViewModel(Tree, *Node);
	if (Widget.IsValid())
	{
		Widget->UpdateView(true, CurrentView);
	}
	OnDialogueStateChanged.Broadcast(true, CurrentView);
}

bool UHalloramaDialogueSubsystem::StartDialogue(const FString& TreeId, FString& OutError)
{
	const FHalloramaDialogueTreeDef* Tree = Trees.Find(TreeId);
	if (!Tree)
	{
		OutError = FString::Printf(TEXT("Unknown dialogue tree: %s"), *TreeId);
		return false;
	}
	const FHalloramaDialogueNodeDef* StartNode = Tree->Nodes.Find(Tree->StartNodeId);
	if (!StartNode)
	{
		OutError = FString::Printf(TEXT("Missing start_node_id '%s' in '%s'"), *Tree->StartNodeId, *TreeId);
		return false;
	}
	if (!IsNodeAvailable(*StartNode))
	{
		OutError = TEXT("Start node skipped (absent or condition unmet)");
		CloseDialogue();
		return false;
	}
	EnterNode(*Tree, Tree->StartNodeId);
	return true;
}

bool UHalloramaDialogueSubsystem::SelectChoice(int32 ChoiceIndex, FString& OutError)
{
	if (!bActive)
	{
		OutError = TEXT("No active dialogue");
		return false;
	}
	const FHalloramaDialogueTreeDef* Tree = Trees.Find(ActiveTreeId);
	const FHalloramaDialogueNodeDef* Node = Tree ? Tree->Nodes.Find(ActiveNodeId) : nullptr;
	if (!Tree || !Node || !Node->Choices.IsValidIndex(ChoiceIndex) || !CurrentView.Choices.IsValidIndex(ChoiceIndex))
	{
		OutError = TEXT("Invalid choice index");
		return false;
	}
	if (!CurrentView.Choices[ChoiceIndex].bUnlocked)
	{
		OutError = CurrentView.Choices[ChoiceIndex].LockedReason;
		return false;
	}

	const FHalloramaDialogueChoiceDef& Choice = Node->Choices[ChoiceIndex];
	if (UHalloramaWorldStateSubsystem* WS = ResolveWS())
	{
		for (const TPair<FName, uint8>& Eff : Choice.Effects)
		{
			WS->SetVar(Eff.Key, Eff.Value, FString::Printf(TEXT("dlg_choice_%s"), *Choice.ChoiceId));
		}
		for (const FName& T : Choice.RemovesTags)
		{
			WS->RemoveGameplayTag(T, FString::Printf(TEXT("dlg_choice_%s"), *Choice.ChoiceId));
		}
		for (const FName& T : Choice.GrantsTags)
		{
			WS->AddGameplayTag(T, FString::Printf(TEXT("dlg_choice_%s"), *Choice.ChoiceId));
		}
	}
	if (UHalloramaSignalBusSubsystem* SB = ResolveSB())
	{
		for (const FString& Sig : Choice.EmitsSignals)
		{
			SB->EmitSignal(Sig, ActiveTreeId);
		}
	}

	if (Choice.NextNodeId.IsEmpty())
	{
		CloseDialogue();
		return true;
	}
	EnterNode(*Tree, Choice.NextNodeId);
	return true;
}

void UHalloramaDialogueSubsystem::CloseDialogue()
{
	bActive = false;
	ActiveTreeId.Empty();
	ActiveNodeId.Empty();
	CurrentView = FHalloramaDialogueViewModel();
	if (Widget.IsValid())
	{
		Widget->UpdateView(false, CurrentView);
	}
	OnDialogueStateChanged.Broadcast(false, CurrentView);
}
