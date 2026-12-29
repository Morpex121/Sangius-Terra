// Experimental process DAG and shared operation semantics (source-only).
// Manual/automation/rune adapters call the same operation core; no hidden physics.
#pragma once

#include "CoreMinimal.h"
#include "CraftProcessTypes.h"
#include "CraftOperationTransaction.h"

namespace CraftRD1
{
	struct FProcessNode
	{
		FName OpId;
		FProcessOperation Operation;
		TArray<FName> InputOpIds; // graph edges, not raw resource keys
	};

	class FProcessGraph
	{
	public:
		TArray<FProcessNode> Nodes;

		bool AddNode(const FProcessNode& Node)
		{
			for (const FProcessNode& N : Nodes)
			{
				if (N.OpId == Node.OpId)
				{
					return false;
				}
			}
			Nodes.Add(Node);
			return true;
		}

		// Kahn topological sort; returns false on cycle or unknown dependency.
		bool TopologicalOrder(TArray<FName>& OutOrder) const
		{
			OutOrder.Reset();
			TSet<FName> Known;
			for (const FProcessNode& N : Nodes)
			{
				Known.Add(N.OpId);
			}
			TMap<FName, int32> Indegree;
			TMap<FName, TArray<FName>> Adj;
			for (const FProcessNode& N : Nodes)
			{
				Indegree.Add(N.OpId, 0);
				Adj.Add(N.OpId, TArray<FName>());
			}
			for (const FProcessNode& N : Nodes)
			{
				for (const FName& Dep : N.InputOpIds)
				{
					if (!Known.Contains(Dep))
					{
						return false;
					}
					Adj.FindChecked(Dep).Add(N.OpId);
					Indegree.FindChecked(N.OpId) += 1;
				}
			}
			TArray<FName> Ready;
			for (const auto& Pair : Indegree)
			{
				if (Pair.Value == 0)
				{
					Ready.Add(Pair.Key);
				}
			}
			while (Ready.Num() > 0)
			{
				Ready.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
				const FName Cur = Ready[0];
				Ready.RemoveAt(0);
				OutOrder.Add(Cur);
				for (const FName& Next : Adj.FindChecked(Cur))
				{
					int32& Deg = Indegree.FindChecked(Next);
					Deg -= 1;
					if (Deg == 0)
					{
						Ready.Add(Next);
					}
				}
			}
			return OutOrder.Num() == Nodes.Num();
		}

		// Adapter identity is provenance only; the same core runs all callers.
		EStatus Execute(const FStoredEntity& Initial, FName AdapterTag,
			FStoredEntity& OutState, TArray<FName>& OutTrace) const
		{
			OutState = Initial;
			OutTrace.Reset();
			if (AdapterTag != FName(TEXT("manual")) && AdapterTag != FName(TEXT("automation"))
				&& AdapterTag != FName(TEXT("rune")))
			{
				return EStatus::InvalidInput;
			}
			TArray<FName> Order;
			if (!TopologicalOrder(Order))
			{
				return EStatus::InvalidInput;
			}
			for (const FName& Id : Order)
			{
				const FProcessNode* Node = Nodes.FindByPredicate([&Id](const FProcessNode& N) { return N.OpId == Id; });
				if (!Node)
				{
					return EStatus::InvalidInput;
				}
				const FProcessOperation& Op = Node->Operation;
				if (Op.Kind == FName(TEXT("heat")))
				{
					OutState.State.EnthalpyJ += Op.HeatJ;
				}
				else if (Op.Kind == FName(TEXT("remove")))
				{
					// Mass removal requires a positive output chunk/mass ledger entry.
					if (Op.OutputEntities.Num() == 0 || !IsFiniteNonNegative(Op.WorkJ))
					{
						return EStatus::Unsupported;
					}
				}
				else if (Op.Kind == FName(TEXT("shape")))
				{
					OutState.State.AlphaPlastic += Op.WorkJ;
				}
				else
				{
					return EStatus::Unsupported;
				}
				OutState.State.Generation += 1;
				OutTrace.Add(Id);
			}
			return EStatus::Ok;
		}
	};
}
