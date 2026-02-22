#include "config.hpp"
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <string>

namespace replayguard {
namespace {

std::string read_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("Cannot open config file: " + path);
    }
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string trim_copy(const std::string& value) {
    std::size_t left = 0;
    while (left < value.size() && std::isspace(static_cast<unsigned char>(value[left]))) {
        ++left;
    }
    std::size_t right = value.size();
    while (right > left && std::isspace(static_cast<unsigned char>(value[right - 1]))) {
        --right;
    }
    return value.substr(left, right - left);
}

bool has_key(const std::string& json, const std::string& key) {
    return json.find("\"" + key + "\"") != std::string::npos;
}

std::string extract_raw(const std::string& json, const std::string& key) {
    const std::string token = "\"" + key + "\"";
    const std::size_t key_pos = json.find(token);
    if (key_pos == std::string::npos) {
        throw std::runtime_error("Missing key in config: " + key);
    }
    const std::size_t colon = json.find(':', key_pos);
    if (colon == std::string::npos) {
        throw std::runtime_error("Invalid json key format: " + key);
    }
    std::size_t start = colon + 1;
    while (start < json.size() && std::isspace(static_cast<unsigned char>(json[start]))) {
        ++start;
    }
    if (start >= json.size()) {
        throw std::runtime_error("Missing value for key: " + key);
    }

    if (json[start] == '"') {
        std::size_t end = json.find('"', start + 1);
        if (end == std::string::npos) {
            throw std::runtime_error("Unterminated string for key: " + key);
        }
        return json.substr(start, end - start + 1);
    }

    std::size_t end = start;
    while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != '\n' && json[end] != '\r') {
        ++end;
    }
    return trim_copy(json.substr(start, end - start));
}

std::int64_t as_i64(const std::string& value, const std::string& key) {
    try {
        return std::stoll(value);
    } catch (...) {
        throw std::runtime_error("Invalid int value for key: " + key);
    }
}

std::uint64_t as_u64(const std::string& value, const std::string& key) {
    try {
        return static_cast<std::uint64_t>(std::stoull(value));
    } catch (...) {
        throw std::runtime_error("Invalid uint value for key: " + key);
    }
}

double as_double(const std::string& value, const std::string& key) {
    try {
        return std::stod(value);
    } catch (...) {
        throw std::runtime_error("Invalid double value for key: " + key);
    }
}

bool as_bool(const std::string& value, const std::string& key) {
    if (value == "true" || value == "True" || value == "1") {
        return true;
    }
    if (value == "false" || value == "False" || value == "0") {
        return false;
    }
    throw std::runtime_error("Invalid bool value for key: " + key);
}

std::string as_string(const std::string& value, const std::string& key) {
    if (value.size() < 2 || value.front() != '"' || value.back() != '"') {
        throw std::runtime_error("Invalid string for key: " + key);
    }
    return value.substr(1, value.size() - 2);
}

}  // namespace

EngineConfig load_config(const std::string& path) {
    const std::string json = read_file(path);
    EngineConfig cfg{};

    cfg.max_order_qty = as_i64(extract_raw(json, "max_order_qty"), "max_order_qty");
    cfg.max_order_notional = as_i64(extract_raw(json, "max_order_notional"), "max_order_notional");
    cfg.max_position_per_symbol = as_i64(extract_raw(json, "max_position_per_symbol"), "max_position_per_symbol");
    cfg.replay_seed = as_u64(extract_raw(json, "replay_seed"), "replay_seed");
    cfg.symbol = as_string(extract_raw(json, "symbol"), "symbol");

    cfg.max_msg_rate_per_sec =
        has_key(json, "max_msg_rate_per_sec") ? as_i64(extract_raw(json, "max_msg_rate_per_sec"), "max_msg_rate_per_sec")
                                              : 500'000;
    cfg.max_live_orders =
        has_key(json, "max_live_orders") ? as_i64(extract_raw(json, "max_live_orders"), "max_live_orders") : 1'000'000;
    cfg.max_order_to_trade_ratio = has_key(json, "max_order_to_trade_ratio")
                                       ? as_double(extract_raw(json, "max_order_to_trade_ratio"), "max_order_to_trade_ratio")
                                       : 100.0;
    cfg.fat_finger_bps = has_key(json, "fat_finger_bps") ? as_i64(extract_raw(json, "fat_finger_bps"), "fat_finger_bps") : 500;
    cfg.order_pool_capacity =
        has_key(json, "order_pool_capacity")
            ? static_cast<std::size_t>(as_u64(extract_raw(json, "order_pool_capacity"), "order_pool_capacity"))
            : static_cast<std::size_t>(2'000'000);
    cfg.kill_on_any_risk_breach = has_key(json, "kill_on_any_risk_breach")
                                      ? as_bool(extract_raw(json, "kill_on_any_risk_breach"), "kill_on_any_risk_breach")
                                      : true;

    if (cfg.max_order_qty <= 0 || cfg.max_order_notional <= 0 || cfg.max_position_per_symbol <= 0) {
        throw std::runtime_error("Core config limits must be positive");
    }
    if (cfg.max_msg_rate_per_sec <= 0 || cfg.max_live_orders <= 0 || cfg.max_order_to_trade_ratio <= 0.0 ||
        cfg.fat_finger_bps < 0) {
        throw std::runtime_error("Extended config limits are invalid");
    }
    if (cfg.order_pool_capacity == 0) {
        throw std::runtime_error("order_pool_capacity must be > 0");
    }
    if (cfg.symbol.empty()) {
        throw std::runtime_error("Config symbol must be non-empty");
    }

    return cfg;
}

}  // namespace replayguard

