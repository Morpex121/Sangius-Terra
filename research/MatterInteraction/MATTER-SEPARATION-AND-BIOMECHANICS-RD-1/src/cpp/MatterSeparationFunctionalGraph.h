// MatterSeparationFunctionalGraph.h — functional graph separated from geometry.
// Losing support/signal/resource changes availability, not node-local state.
// No scripted immunity or weapon/character-name rules.
#pragma once
#include "MatterSeparationTypes.h"

namespace MatterSeparationRd
{
	constexpr int32_t MrMaxNodes = 32;
	constexpr int32_t MrMaxEdges = 96;

	enum class EEdgeKind : uint8_t { Support = 0, Signal = 1, Resource = 2, Actuator = 3 };
	enum class ENodeKind : uint8_t { Source = 0, Core = 1, Support = 2, Actuator = 3, Resource = 4, Sensor = 5 };

	struct FGraphNode
	{
		uint32_t NodeId = 0;
		ENodeKind Kind = ENodeKind::Sensor;
		bool bAliveOrPowered = false;
		double WorkJ = 0.0;
		double ResourceJ = 0.0;
		double ResourceCostJ = 0.0;
		double ChargeJ = 0.0;
		double TemperatureK = 310.0;
		uint64_t LocalStateHash = 0;
	};

	struct FGraphEdge
	{
		EEdgeKind Kind = EEdgeKind::Support;
		uint32_t A = 0;
		uint32_t B = 0;
	};

	struct FGraph
	{
		FGraphNode Nodes[MrMaxNodes];
		int32_t NodeCount = 0;
		FGraphEdge Edges[MrMaxEdges];
		int32_t EdgeCount = 0;
	};

	struct FFunctionResult
	{
		bool bAvailable = false;
		bool bSupportPathToCore = false;
		bool bSignalReachable = false;
		bool bResourceAvailable = false;
		EFailure Failure = EFailure::None;
	};

	int32_t MrFindNode(const FGraph& G, uint32_t NodeId);
	bool MrRemoveEdge(FGraph& G, EEdgeKind Kind, uint32_t A, uint32_t B);
	bool MrAddEdge(FGraph& G, EEdgeKind Kind, uint32_t A, uint32_t B);
	// Independent oracle: breadth-first reachability, no cached state.
	FFunctionResult MrEvaluateActuator(const FGraph& G, uint32_t ActuatorNodeId);
	bool MrTickAvailability(const FGraph& G, bool* OutAvailableById, int32_t Capacity);
}
