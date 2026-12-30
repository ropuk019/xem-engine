#include "ai/BehaviorTree.h"

namespace xem::ai {

Status Sequence::tick(Blackboard& bb, float dt) {
    while (index < children.size()) {
        Status s = children[index]->tick(bb, dt);
        if (s == Status::Running) return Status::Running;
        if (s == Status::Failure) { index = 0; return Status::Failure; }
        ++index;
    }
    index = 0;
    return Status::Success;
}

Status Selector::tick(Blackboard& bb, float dt) {
    for (auto& c : children) {
        Status s = c->tick(bb, dt);
        if (s == Status::Success) return Status::Success;
        if (s == Status::Running) return Status::Running;
    }
    return Status::Failure;
}

Ref<Sequence> sequence(std::string name, std::vector<Ref<Node>> children) {
    auto n = std::make_shared<Sequence>(std::move(name));
    n->children = std::move(children);
    return n;
}
Ref<Selector> selector(std::string name, std::vector<Ref<Node>> children) {
    auto n = std::make_shared<Selector>(std::move(name));
    n->children = std::move(children);
    return n;
}
Ref<Action> action(std::string name, std::function<Status(Blackboard&, float)> fn) {
    return std::make_shared<Action>(std::move(name), std::move(fn));
}
Ref<Condition> condition(std::string name, std::function<bool(Blackboard&)> fn) {
    return std::make_shared<Condition>(std::move(name), std::move(fn));
}

} // namespace xem::ai
