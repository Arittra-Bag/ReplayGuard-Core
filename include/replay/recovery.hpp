#pragma once

#include "config.hpp"
#include <cstddef>
#include <cstdint>
#include <string>

namespace replayguard::replay {

struct SnapshotState {
    std::size_t offset_records{};
    bool validate_expected_hash{false};
    std::uint64_t expected_hash{};
};

struct RecoveryResult {
    bool checksum_ok{false};
    std::size_t replayed_events{};
    std::uint64_t final_state_hash{};
    std::int64_t net_position{};
};

RecoveryResult recover_state(const EngineConfig& config, const std::string& journal_path, std::size_t offset_records = 0);
RecoveryResult recover_state(const EngineConfig& config, const std::string& journal_path, const SnapshotState& snapshot);

}  // namespace replayguard::replay
