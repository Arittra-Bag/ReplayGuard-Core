#include "replay/recovery.hpp"
#include "engine.hpp"
#include "journal/journal.hpp"

namespace replayguard::replay {

RecoveryResult recover_state(const EngineConfig& config, const std::string& journal_path, std::size_t offset_records) {
    journal::JournalReader reader(journal_path);

    RecoveryResult out;
    out.checksum_ok = reader.checksum_verify();
    const std::vector<Event> events = reader.read_event_stream(offset_records);

    Engine engine(config);
    const ProcessResult result = engine.run(events, true);

    out.replayed_events = events.size();
    out.final_state_hash = result.final_state_hash;
    out.net_position = result.net_position;
    return out;
}

RecoveryResult recover_state(const EngineConfig& config, const std::string& journal_path, const SnapshotState& snapshot) {
    RecoveryResult out = recover_state(config, journal_path, snapshot.offset_records);
    if (snapshot.validate_expected_hash && out.final_state_hash != snapshot.expected_hash) {
        out.checksum_ok = false;
    }
    return out;
}

}  // namespace replayguard::replay
