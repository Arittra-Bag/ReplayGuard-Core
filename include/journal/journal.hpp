#pragma once

#include "types.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace replayguard::journal {

enum class RecordKind : std::uint8_t {
    Event = 1,
    Rejection = 2,
    Fill = 3,
};

struct JournalRecord {
    RecordKind kind{RecordKind::Event};
    std::vector<std::uint8_t> payload;
};

class JournalWriter {
public:
    explicit JournalWriter(const std::string& path, bool truncate_file = false);

    void append(const JournalRecord& record);
    void append_event(const Event& event);
    void append_rejection(const Rejection& rejection);
    void append_fill(const Fill& fill);

    void fsync_policy(bool enabled);

private:
    std::string path_;
    bool fsync_each_write_{false};
};

class JournalReader {
public:
    explicit JournalReader(std::string path);

    [[nodiscard]] std::vector<JournalRecord> replay_from(std::size_t offset_records) const;
    [[nodiscard]] bool checksum_verify(std::size_t* bad_record_index = nullptr) const;
    [[nodiscard]] std::vector<Event> read_event_stream(std::size_t offset_records) const;

private:
    std::string path_;
};

}  // namespace replayguard::journal

