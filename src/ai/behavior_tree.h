#pragma once

// Reactive nodes recheck higher priorities each decision. Persistent action state
// (movement, spell sequences, cooldowns) belongs to the individual bot's Brain.
namespace ai::bt {

enum class Status { Failure, Running, Success };

template <typename... Children>
Status Selector(Children&&... children) {
    Status status = Status::Failure;
    ((status = children(), status != Status::Failure) || ...);
    return status;
}

template <typename... Children>
Status Sequence(Children&&... children) {
    Status status = Status::Success;
    ((status = children(), status == Status::Success) && ...);
    return status;
}

inline Status Check(bool condition) {
    return condition ? Status::Success : Status::Failure;
}

}  // namespace ai::bt
