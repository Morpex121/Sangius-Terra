// MatterSeparationFunctionalGraph.cpp — BFS reachability over typed edges.
#include "MatterSeparationFunctionalGraph.h"

namespace MatterSeparationRd
{
	int32_t MrFindNode(const FGraph& G, uint32_t NodeId)
	{
		for (int32_t i = 0; i < G.NodeCount; ++i)
		{
			if (G.Nodes[i].NodeId == NodeId) { return i; }
		}
		return -1;
	}

	bool MrRemoveEdge(FGraph& G, EEdgeKind Kind, uint32_t A, uint32_t B)
	{
		for (int32_t i = 0; i < G.EdgeCount; ++i)
		{
			if (G.Edges[i].Kind == Kind && G.Edges[i].A == A && G.Edges[i].B == B)
			{
				for (int32_t j = i; j + 1 < G.EdgeCount; ++j) { G.Edges[j] = G.Edges[j + 1]; }
				--G.EdgeCount;
				return true;
			}
		}
		return false;
	}

	bool MrAddEdge(FGraph& G, EEdgeKind Kind, uint32_t A, uint32_t B)
	{
		if (G.EdgeCount >= MrMaxEdges) { return false; }
		G.Edges[G.EdgeCount++] = FGraphEdge{ Kind, A, B };
		return true;
	}

	FFunctionResult MrEvaluateActuator(const FGraph& G, uint32_t ActuatorNodeId)
	{
		FFunctionResult R;
		const int32_t AI = MrFindNode(G, ActuatorNodeId);
		if (AI < 0 || G.Nodes[AI].Kind != ENodeKind::Actuator) { R.Failure = EFailure::InvalidInput; return R; }
		// Support component (undirected) containing the actuator.
		uint32_t Queue[MrMaxNodes];
		int32_t Head = 0, Tail = 0;
		bool Seen[MrMaxNodes] = {};
		Seen[AI] = true;
		Queue[Tail++] = ActuatorNodeId;
		bool bHasCore = false, bHasReservoir = false;
		while (Head < Tail)
		{
			const uint32_t Cur = Queue[Head++];
			const int32_t CI = MrFindNode(G, Cur);
			if (CI < 0) { continue; }
			if (G.Nodes[CI].Kind == ENodeKind::Core) { bHasCore = true; }
			if (G.Nodes[CI].Kind == ENodeKind::Resource) { bHasReservoir = true; }
			for (int32_t e = 0; e < G.EdgeCount; ++e)
			{
				const FGraphEdge& E = G.Edges[e];
				if (E.Kind != EEdgeKind::Support) { continue; }
				uint32_t Other = 0;
				if (E.A == Cur) { Other = E.B; }
				else if (E.B == Cur) { Other = E.A; }
				else { continue; }
				const int32_t OI = MrFindNode(G, Other);
				if (OI >= 0 && !Seen[OI]) { Seen[OI] = true; Queue[Tail++] = Other; }
			}
		}
		R.bSupportPathToCore = bHasCore && bHasReservoir;
		// Signal reachability from active/powered sources (directed edges).
		bool SigSeen[MrMaxNodes] = {};
		Head = 0; Tail = 0;
		for (int32_t i = 0; i < G.NodeCount; ++i)
		{
			const FGraphNode& N = G.Nodes[i];
			const bool bActive = (N.Kind == ENodeKind::Source) &&
				(N.bAliveOrPowered || (N.WorkJ > 0.0));
			if (bActive) { SigSeen[i] = true; Queue[Tail++] = N.NodeId; }
		}
		while (Head < Tail)
		{
			const uint32_t Cur = Queue[Head++];
			for (int32_t e = 0; e < G.EdgeCount; ++e)
			{
				const FGraphEdge& E = G.Edges[e];
				if (E.Kind != EEdgeKind::Signal || E.A != Cur) { continue; }
				const int32_t OI = MrFindNode(G, E.B);
				if (OI >= 0 && !SigSeen[OI]) { SigSeen[OI] = true; Queue[Tail++] = E.B; }
			}
		}
		R.bSignalReachable = SigSeen[AI];
		// Resource edge and reservoir amount in the same support component.
		int32_t Reservoir = -1;
		for (int32_t i = 0; i < G.NodeCount; ++i)
		{
			if (G.Nodes[i].Kind == ENodeKind::Resource) { Reservoir = i; break; }
		}
		bool bResourceEdge = false;
		for (int32_t e = 0; e < G.EdgeCount; ++e)
		{
			if (G.Edges[e].Kind == EEdgeKind::Resource && G.Edges[e].B == ActuatorNodeId) { bResourceEdge = true; }
		}
		R.bResourceAvailable = bHasReservoir && bResourceEdge && Reservoir >= 0 &&
			G.Nodes[Reservoir].ResourceJ >= G.Nodes[AI].ResourceCostJ;
		R.bAvailable = R.bSupportPathToCore && R.bSignalReachable && R.bResourceAvailable;
		R.Failure = EFailure::None;
		return R;
	}

	bool MrTickAvailability(const FGraph& G, bool* OutAvailableById, int32_t Capacity)
	{
		if (!OutAvailableById || Capacity < G.NodeCount) { return false; }
		for (int32_t i = 0; i < G.NodeCount; ++i)
		{
			OutAvailableById[i] = (G.Nodes[i].Kind == ENodeKind::Actuator) &&
				MrEvaluateActuator(G, G.Nodes[i].NodeId).bAvailable;
		}
		return true;
	}
}
