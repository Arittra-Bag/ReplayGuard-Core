#include "journal/journal.hpp"
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace replayguard::journal {
namespace {

constexpr std::uint32_t kMagic = 0x52474A31U;  // RGJ1
constexpr std::uint16_t kVersion = 1;

struct RecordHeader {
    std::uint32_t magic{kMagic};
    std::uint16_t version{kVersion};
    std::uint8_t kind{};
    std::uint32_t payload_size{};
    std::uint64_t checksum{};
};

std::uint64_t fnv1a_bytes(const std::uint8_t* data, std::size_t size) {
    std::uint64_t h = 1469598103934665603ULL;
    constexpr std::uint64_t prime = 1099511628211ULL;
    for (std::size_t i = 0; i < size; ++i) {
        h ^= static_cast<std::uint64_t>(data[i]);
        h *= prime;
    }
    return h;
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFU));
    }
}

void append_i64(std::vector<std::uint8_t>& out, std::int64_t v) { append_u64(out, static_cast<std::uint64_t>(v)); }

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFU));
    }
}

std::uint64_t read_u64(const std::vector<std::uint8_t>& in, std::size_t& p) {
    if (p + 8 > in.size()) {
        throw std::runtime_error("journal payload underflow u64");
    }
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        v |= static_cast<std::uint64_t>(in[p++]) << (i * 8);
    }
    return v;
}

std::int64_t read_i64(const std::vector<std::uint8_t>& in, std::size_t& p) { return static_cast<std::int64_t>(read_u64(in, p)); }

std::uint32_t read_u32(const std::vector<std::uint8_t>& in, std::size_t& p) {
    if (p + 4 > in.size()) {
        throw std::runtime_error("journal payload underflow u32");
    }
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
        v |= static_cast<std::uint32_t>(in[p++]) << (i * 8);
    }
    return v;
}

void append_string(std::vector<std::uint8_t>& out, const std::string& s) {
    if (s.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        throw std::runtime_error("string too large for journal");
    }
    append_u32(out, static_cast<std::uint32_t>(s.size()));
    out.insert(out.end(), s.begin(), s.end());
}

std::string read_string(const std::vector<std::uint8_t>& in, std::size_t& p) {
    const std::uint32_t n = read_u32(in, p);
    if (p + n > in.size()) {
        throw std::runtime_error("journal payload underflow string");
    }
    const std::string out(in.begin() + static_cast<std::ptrdiff_t>(p),
                          in.begin() + static_cast<std::ptrdiff_t>(p + n));
    p += n;
    return out;
}

std::vector<std::uint8_t> encode_event(const Event& event) {
    std::vector<std::uint8_t> payload;
    payload.reserve(64 + event.symbol.size());
    append_u64(payload, event.ts_ns);
    payload.push_back(static_cast<std::uint8_t>(event.type));
    append_u64(payload, event.order_id);
    payload.push_back(static_cast<std::uint8_t>(event.side));
    append_i64(payload, event.price_ticks);
    append_i64(payload, event.qty);
    append_u64(payload, static_cast<std::uint64_t>(event.index));
    append_string(payload, event.symbol);
    return payload;
}

Event decode_event(const std::vector<std::uint8_t>& payload) {
    std::size_t p = 0;
    Event e;
    e.ts_ns = read_u64(payload, p);
    e.type = static_cast<EventType>(payload.at(p++));
    e.order_id = read_u64(payload, p);
    e.side = static_cast<Side>(payload.at(p++));
    e.price_ticks = read_i64(payload, p);
    e.qty = read_i64(payload, p);
    e.index = static_cast<std::size_t>(read_u64(payload, p));
    e.symbol = read_string(payload, p);
    return e;
}

std::vector<std::uint8_t> encode_rejection(const Rejection& rejection) {
    std::vector<std::uint8_t> payload;
    payload.reserve(32 + rejection.reason.size());
    append_u64(payload, static_cast<std::uint64_t>(rejection.event_index));
    append_string(payload, rejection.reason);
    return payload;
}

std::vector<std::uint8_t> encode_fill(const Fill& fill) {
    std::vector<std::uint8_t> payload;
    payload.reserve(48);
    append_u64(payload, fill.aggressor_order_id);
    append_u64(payload, fill.resting_order_id);
    payload.push_back(static_cast<std::uint8_t>(fill.aggressor_side));
    append_i64(payload, fill.price_ticks);
    append_i64(payload, fill.qty);
    return payload;
}

void append_record_to_file(const std::string& path, const JournalRecord& record, bool flush) {
    std::ofstream out(path, std::ios::binary | std::ios::app);
    if (!out) {
        throw std::runtime_error("cannot open journal for append: " + path);
    }

    RecordHeader header;
    header.kind = static_cast<std::uint8_t>(record.kind);
    if (record.payload.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        throw std::runtime_error("journal payload too large");
    }
    header.payload_size = static_cast<std::uint32_t>(record.payload.size());
    header.checksum = fnv1a_bytes(record.payload.data(), record.payload.size()) ^
                      static_cast<std::uint64_t>(header.kind + 0x9e3779b97f4a7c15ULL);

    out.write(reinterpret_cast<const char*>(&header), sizeof(header));
    if (!record.payload.empty()) {
        out.write(reinterpret_cast<const char*>(record.payload.data()),
                  static_cast<std::streamsize>(record.payload.size()));
    }
    if (flush) {
        out.flush();
    }
}

std::vector<JournalRecord> read_records_from_file(const std::string& path, std::size_t offset_records, bool verify_checksum,
                                                  std::size_t* bad_idx) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open journal for read: " + path);
    }

    std::vector<JournalRecord> out;
    std::size_t index = 0;
    while (true) {
        RecordHeader header{};
        in.read(reinterpret_cast<char*>(&header), sizeof(header));
        if (in.eof()) {
            break;
        }
        if (!in) {
            throw std::runtime_error("journal header read failed");
        }
        if (header.magic != kMagic || header.version != kVersion) {
            throw std::runtime_error("journal header mismatch");
        }

        std::vector<std::uint8_t> payload(header.payload_size);
        if (header.payload_size > 0) {
            in.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
            if (!in) {
                throw std::runtime_error("journal payload read failed");
            }
        }

        if (verify_checksum) {
            const std::uint64_t expected = fnv1a_bytes(payload.data(), payload.size()) ^
                                           static_cast<std::uint64_t>(header.kind + 0x9e3779b97f4a7c15ULL);
            if (expected != header.checksum) {
                if (bad_idx != nullptr) {
                    *bad_idx = index;
                }
                return {};
            }
        }

        if (index >= offset_records) {
            out.push_back(JournalRecord{static_cast<RecordKind>(header.kind), std::move(payload)});
        }
        ++index;
    }
    return out;
}

}  // namespace

JournalWriter::JournalWriter(const std::string& path, bool truncate_file) : path_(path) {
    if (truncate_file) {
        std::ofstream out(path_, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("cannot create journal: " + path_);
        }
    }
}

void JournalWriter::append(const JournalRecord& record) { append_record_to_file(path_, record, fsync_each_write_); }

void JournalWriter::append_event(const Event& event) { append(JournalRecord{RecordKind::Event, encode_event(event)}); }

void JournalWriter::append_rejection(const Rejection& rejection) {
    append(JournalRecord{RecordKind::Rejection, encode_rejection(rejection)});
}

void JournalWriter::append_fill(const Fill& fill) { append(JournalRecord{RecordKind::Fill, encode_fill(fill)}); }

void JournalWriter::fsync_policy(bool enabled) { fsync_each_write_ = enabled; }

JournalReader::JournalReader(std::string path) : path_(std::move(path)) {}

std::vector<JournalRecord> JournalReader::replay_from(std::size_t offset_records) const {
    return read_records_from_file(path_, offset_records, false, nullptr);
}

bool JournalReader::checksum_verify(std::size_t* bad_record_index) const {
    std::size_t bad = std::numeric_limits<std::size_t>::max();
    const std::vector<JournalRecord> records = read_records_from_file(path_, 0, true, &bad);
    if (bad != std::numeric_limits<std::size_t>::max()) {
        if (bad_record_index != nullptr) {
            *bad_record_index = bad;
        }
        return false;
    }
    return true;
}

std::vector<Event> JournalReader::read_event_stream(std::size_t offset_records) const {
    std::vector<JournalRecord> records = replay_from(offset_records);
    std::vector<Event> events;
    for (const JournalRecord& record : records) {
        if (record.kind == RecordKind::Event) {
            events.push_back(decode_event(record.payload));
        }
    }
    return events;
}

}  // namespace replayguard::journal
