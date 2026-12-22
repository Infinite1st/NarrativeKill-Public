#pragma once
#include <nlohmann/json.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace narrative {
using Json = nlohmann::json;
struct Input {
    std::uint64_t eventId;
    std::uint32_t listener;
    std::string text;
};
struct Candidate { std::uint32_t id; std::string name; };

inline bool HasNarration(std::string_view text) {
    // Allows dialogue alongside explicit roleplay, but not bare speech or markup
    // with an unmatched/empty pair of stars.
    std::size_t open = 0;
    while ((open = text.find('*', open)) != std::string_view::npos) {
        const auto close = text.find('*', open + 1);
        if (close == std::string_view::npos) return false;
        if (text.substr(open + 1, close - open - 1).find_first_not_of(" \t\r\n*") != std::string_view::npos)
            return true;
        open = close + 1;
    }
    return false;
}

inline std::optional<Json> LatestPlayerEvent(const Json& history, std::uint64_t uuid) {
    if (!history.is_array() || !uuid) return {};
    std::optional<Json> latest;
    std::uint64_t maxId = 0;
    for (const auto& event : history) {
        try {
            if (!event.is_object() || event.value("originatingActor", std::uint64_t{0}) != uuid)
                continue;
            const auto type = event.value("type", std::string{});
            if (type != "dialogue_player_text" && type != "dialogue_player_stt" && type != "direct_narration")
                continue;
            const auto id = event.value("id", std::uint64_t{0});
            if (id > maxId) { latest = event; maxId = id; }
        } catch (const std::exception&) {}
    }
    return latest;
}

inline std::optional<Input> ParseStoredInput(const Json& event, std::uint32_t listener) {
    try {
        if (!event.is_object() || !event.contains("data")) return {};
        const auto type = event.value("type", std::string{});
        if (type != "dialogue_player_text" && type != "direct_narration") return {};
        auto data = event["data"].is_string() ?
            Json::parse(event["data"].get<std::string>(), nullptr, false) : event["data"];
        if (!data.is_object() || data.contains("_skyrimnet")) return {};
        std::string text;
        if (data.contains("input") && data["input"].is_object()) {
            const auto& input = data["input"];
            if (input.value("source", std::string{}) != "typed" ||
                input.value("transformed", false)) return {};
            text = input.value("raw", std::string{});
        } else if (type == "direct_narration") {
            text = data.value("narration", std::string{});
            if (text.size() < 3 || text.front() != '*' || text.back() != '*') return {};
        } else return {};
        const auto id = event.value("id", std::uint64_t{0});
        if (!id || text.size() > 4096 || !HasNarration(text)) return {};
        return Input{id, listener, std::move(text)};
    } catch (const std::exception&) { return {}; }
}

inline std::optional<std::string> ParseTarget(std::string_view raw) {
    try {
        const auto j = Json::parse(raw, nullptr, false);
        if (!j.is_object() || j.size() != 1 || !j.contains("target") || !j["target"].is_string()) return {};
        auto target = j["target"].get<std::string>();
        if (target.empty() || target.size() > 256) return {};
        return target;
    } catch (const std::exception&) { return {}; }
}

inline std::optional<std::uint32_t> ResolveTarget(std::string_view target, std::uint32_t listener,
                                                   const std::vector<Candidate>& candidates) {
    for (const auto& c : candidates) {
        if (c.id && c.id != 0x14 && c.id == listener &&
            (target == "addressed" || c.name == target)) return c.id;
    }
    if (target == "addressed") return {};
    std::uint32_t match = 0;
    for (const auto& c : candidates) {
        if (!c.id || c.id == 0x14 || c.name != target) continue;
        if (match && match != c.id) return {};
        match = c.id;
    }
    return match ? std::optional<std::uint32_t>(match) : std::nullopt;
}

inline std::optional<std::uint32_t> ParseChoice(std::string_view wire, const Json& candidates) {
    try {
        const auto result = Json::parse(wire, nullptr, false);
        if (!result.is_object() || result.size() != 2 ||
            result.value("result", std::string{}) != "kill" ||
            !result.contains("target") || !result["target"].is_number_unsigned()) return {};
        const auto id = result["target"].get<std::uint64_t>();
        if (id == 0 || id == 0x14 || id > UINT32_MAX) return {};
        for (const auto& candidate : candidates)
            if (candidate.value("id", 0u) == id)
                return static_cast<std::uint32_t>(id);
    } catch (const std::exception&) {}
    return {};
}

inline std::optional<std::pair<std::uint64_t,bool>> ParseApproval(std::string_view raw) {
    try {
        const auto j = Json::parse(raw, nullptr, false);
        if (!j.is_object() || j.size() != 2 || !j.contains("ticket") || !j["ticket"].is_string() ||
            !j.contains("choice") || !j["choice"].is_string()) return {};
        const auto ticket = j["ticket"].get<std::string>();
        if (ticket.empty() || ticket.size() > 20 || ticket.find_first_not_of("0123456789") != std::string::npos)
            return {};
        const auto number = std::stoull(ticket);
        if (!number) return {};
        const auto choice = j["choice"].get<std::string>();
        if (choice != "kill" && choice != "cancel") return {};
        return std::pair<std::uint64_t,bool>{number, choice == "kill"};
    } catch (const std::exception&) { return {}; }
}
} // namespace narrative
