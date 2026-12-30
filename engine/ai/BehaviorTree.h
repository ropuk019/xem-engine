#pragma once
#include "core/Common.h"

namespace xem::ai {

class Blackboard {
public:
    std::unordered_map<std::string, float> numbers;
    std::unordered_map<std::string, std::string> strings;
    std::unordered_map<std::string, u64> entities;

    float getNum(const std::string& k, float d = 0) const {
        auto it = numbers.find(k);
        return it == numbers.end() ? d : it->second;
    }
    void setNum(const std::string& k, float v) { numbers[k] = v; }
    std::string getStr(const std::string& k, const std::string& d = "") const {
        auto it = strings.find(k);
        return it == strings.end() ? d : it->second;
    }
    void setStr(const std::string& k, std::string v) { strings[k] = std::move(v); }
};

enum class Status { Success, Failure, Running };

class Node {
public:
    std::string name;
    virtual ~Node() = default;
    virtual Status tick(Blackboard& bb, float dt) = 0;
};

class Sequence : public Node {
public:
    std::vector<Ref<Node>> children;
    size_t index = 0;
    Sequence() = default;
    explicit Sequence(std::string n) { name = std::move(n); }
    Status tick(Blackboard& bb, float dt) override;
};

class Selector : public Node {
public:
    std::vector<Ref<Node>> children;
    Selector() = default;
    explicit Selector(std::string n) { name = std::move(n); }
    Status tick(Blackboard& bb, float dt) override;
};

class Action : public Node {
public:
    std::function<Status(Blackboard&, float)> fn;
    explicit Action(std::string n, std::function<Status(Blackboard&, float)> f)
        : fn(std::move(f)) { name = std::move(n); }
    Status tick(Blackboard& bb, float dt) override { return fn ? fn(bb, dt) : Status::Failure; }
};

class Condition : public Node {
public:
    std::function<bool(Blackboard&)> fn;
    explicit Condition(std::string n, std::function<bool(Blackboard&)> f) : fn(std::move(f)) {
        name = std::move(n);
    }
    Status tick(Blackboard& bb, float) override { return fn && fn(bb) ? Status::Success : Status::Failure; }
};

// Fluent builder helpers.
Ref<Sequence> sequence(std::string name, std::vector<Ref<Node>> children);
Ref<Selector> selector(std::string name, std::vector<Ref<Node>> children);
Ref<Action> action(std::string name, std::function<Status(Blackboard&, float)> fn);
Ref<Condition> condition(std::string name, std::function<bool(Blackboard&)> fn);

} // namespace xem::ai
