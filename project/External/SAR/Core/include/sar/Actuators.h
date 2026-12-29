// SAR actuators: mock/SYNTHETIC executors only in the standalone bootstrap.
// Real UE actuators are separate future gates; SAR never edits UE settings here.
#pragma once

#include "sar/Types.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace sar {

struct ActuatorConfig {
    std::string id;
    std::string owner_subsystem;
    ResourceId resource = ResourceId::CpuGame;
    bool mock = true;
    std::string implementation = "SYNTHETIC";
    bool available = true;
    double latency_ms = 0.0;
    double freed_per_step = 0.0; // ms or MB depending on actuator
    std::string unit = "ms";
    int min_level = 0;
    int max_level = 4;
    int start_level = 0;
    bool fail_next = false;
    bool fail_always = false;
    std::string notes;
};

struct ActuatorInfo {
    std::string id;
    std::string owner_subsystem;
    ResourceId resource = ResourceId::CpuGame;
    bool mock = true;
    std::string implementation;
    bool available = true;
    std::string unit;
    int current_level = 0;
    int min_level = 0;
    int max_level = 4;
    int pending_count = 0;
    int applied_count = 0;
    int failed_count = 0;
    int refused_count = 0;
    std::string status;
    std::string notes;
};

class IActuator {
public:
    virtual ~IActuator() = default;
    virtual const ActuatorConfig& Config() const = 0;
    virtual int CurrentLevel() const = 0;
    virtual Acknowledgement Apply(const ActionRequest& req, double now_ms) = 0;
    virtual void Tick(double now_ms, std::vector<Acknowledgement>& out) = 0;
    virtual ActuatorInfo Info() const = 0;
};

class MockActuator : public IActuator {
public:
    explicit MockActuator(ActuatorConfig cfg);
    const ActuatorConfig& Config() const override { return cfg_; }
    int CurrentLevel() const override { return current_level_; }
    Acknowledgement Apply(const ActionRequest& req, double now_ms) override;
    void Tick(double now_ms, std::vector<Acknowledgement>& out) override;
    ActuatorInfo Info() const override;

private:
    struct Pending {
        ActionRequest req;
        Acknowledgement ack;
        double complete_at_ms = 0.0;
    };
    ActuatorConfig cfg_;
    int current_level_ = 0;
    uint64_t revision_ = 0;
    std::map<std::string, Pending> pending_;
    std::map<std::string, Acknowledgement> finished_; // decision_id -> final ack
    std::map<std::string, Acknowledgement> all_acks_; // idempotency including pending
    int applied_count_ = 0;
    int failed_count_ = 0;
    int refused_count_ = 0;
    int fail_remaining_ = 0;
};

class ActuatorRegistry {
public:
    void Register(std::shared_ptr<IActuator> actuator);
    bool Has(const std::string& action_id) const;
    // Returns false if action id is owned by a different subsystem (conflict).
    bool Dispatch(const ActionRequest& req, double now_ms, Acknowledgement& out);
    // Complete pending work; returns newly completed acknowledgements.
    std::vector<Acknowledgement> Tick(double now_ms);
    std::vector<ActuatorInfo> List() const;
    std::vector<Acknowledgement> AllAcks() const;
    std::shared_ptr<IActuator> Get(const std::string& action_id) const;

private:
    std::map<std::string, std::shared_ptr<IActuator>> actuators_;
    std::map<std::string, Acknowledgement> ack_by_decision_; // idempotency
    std::map<std::string, std::string> owner_claims_;        // action_id -> owner
    int conflict_count_ = 0;
    int duplicate_count_ = 0;
};

} // namespace sar
