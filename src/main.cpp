#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "Policy.h"
#include "vendor/MagelightUI_Mod.h"

namespace {
using narrative::Json;
using Clock = std::chrono::steady_clock;
using RegisterEvent = std::uint64_t (*)(const char*, std::function<void(const char*)>);
using SendPrompt = bool (*)(const char*, const char*, const char*, std::function<void(const char*, int)>);
using GetVersion = int (*)();

SendPrompt sendPrompt = nullptr;
std::atomic_bool registered{false}, ready{false};
std::atomic<std::uint64_t> generation{0}, nextTicket{1};
constexpr float maxDistance = 2500.0f;

struct Classification {
    std::uint64_t generation, ticket, eventId;
    Clock::time_point deadline;
    RE::FormID cell = 0;
};
std::mutex stateMutex;
std::uint64_t latestSeen = 0;

struct Request {
    std::uint64_t generation, ticket, eventId;
    RE::FormID cell, victim;
};
MAGELIGHT_API::MagelightMod ui;
MAGELIGHT_API::ViewId view = 0;
std::optional<Request> pending; // game thread only
std::atomic_bool waiting{false};

bool Nearby(RE::Actor* actor, RE::PlayerCharacter* player) {
    return actor && player && actor != player && !actor->IsDead(false) &&
        !actor->IsDisabled() && actor->Is3DLoaded() &&
        actor->GetParentCell() == player->GetParentCell() &&
        actor->GetPosition().GetDistance(player->GetPosition()) <= maxDistance;
}

// Only the fixed setessential command is emitted; the kill itself is native.
bool ClearEssential(RE::Actor* actor) {
    auto* base = actor->GetActorBase();
    auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
    auto* script = factory && base ? factory->Create() : nullptr;
    if (!script) return false;
    script->SetCommand(std::format("setessential {:08X} 0", base->GetFormID()));
    script->CompileAndRun(nullptr);
    delete script;
    return true;
}

RE::Actor* Resolve(const Request& request) {
    if (!ready.load() || generation.load() != request.generation) return nullptr;
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !player->GetParentCell() ||
        player->GetParentCell()->GetFormID() != request.cell) return nullptr;
    auto* actor = RE::TESForm::LookupByID<RE::Actor>(request.victim);
    return Nearby(actor, player) ? actor : nullptr;
}

bool ApplyKill(const Request& request, bool clearEssential) {
    auto* actor = Resolve(request);
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!actor || !player) {
        SKSE::log::info("Request {}: target {:08X} no longer eligible", request.ticket, request.victim);
        return false;
    }
    if (clearEssential) {
        SKSE::log::info("Request {}: clearing essential flag for {:08X}", request.ticket, request.victim);
        if (!ClearEssential(actor)) {
            SKSE::log::warn("Request {}: clear essential failed", request.ticket);
            return false;
        }
    }
    // Attribution is carried by the engine's own kill event.
    SKSE::log::info("Request {}: KillImpl victim={:08X}, killer={:08X}", request.ticket, request.victim, player->GetFormID());
    actor->KillImpl(player, 0.0f, true, true);
    SKSE::log::info("Request {}: native kill submitted (actual death is reported by the engine)", request.ticket);
    return true;
}

void ClosePrompt() {
    if (ui && view) {
        ui.v4()->CancelUIModeRequest(ui.id());
        ui.v4()->ReleaseUIMode(ui.id());
        ui.v4()->ShowView(view, false);
    }
}
void CancelPending(std::string_view reason, bool closeMode = true) {
    if (pending) {
        SKSE::log::info("Request {}: Magelight Cancel ({})", pending->ticket, reason);
        pending.reset();
    }
    waiting = false;
    if (closeMode) ClosePrompt();
    else if (ui && view) ui.v4()->ShowView(view, false);
}

struct Choice { std::uint64_t ticket; bool kill; };
void OnChoiceGameThread(void* raw) {
    std::unique_ptr<Choice> choice(static_cast<Choice*>(raw));
    if (!pending || pending->ticket != choice->ticket) {
        SKSE::log::info("Stale Magelight selection ignored");
        return;
    }
    const auto request = *pending;
    pending.reset();
    waiting = false;
    ClosePrompt();
    SKSE::log::info("Request {}: Magelight choice {}", request.ticket, choice->kill ? "Kill" : "Cancel");
    if (choice->kill) ApplyKill(request, true);
}
void OnChoice(MAGELIGHT_API::ViewId source, const char* raw, void*) {
    // Magelight's JS listener runs on the render thread; no game objects here.
    if (source != view || !raw || !ui) return;
    const auto parsed = narrative::ParseApproval(raw);
    if (!parsed) return;
    auto choice = std::make_unique<Choice>(Choice{parsed->first, parsed->second});
    if (ui.v4()->PostGameTask(OnChoiceGameThread, choice.get()) == MAGELIGHT_API::Result::Ok)
        choice.release();
    else
        SKSE::log::warn("Magelight selection could not be posted to game thread");
}

void InitMagelight() {
    // The host bundled by SeverActions provides this API; no vanilla menu fallback.
    if (!ui.acquire("NarrativeKill", "Narrative Kill", 1, 5, 0)) {
        SKSE::log::warn("Magelight UI 1.5+ unavailable; essential actions will be declined");
        return;
    }
    wchar_t exe[MAX_PATH]{};
    const auto length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!length || length >= MAX_PATH) return;
    auto path = std::filesystem::path(exe).parent_path() /
        L"Data" / L"Magelight" / L"NarrativeKill" / L"views" / L"KillPrompt" / L"index.html";
    const auto utf8 = path.u8string();
    const std::string page(reinterpret_cast<const char*>(utf8.data()), utf8.size());
    view = ui.createView("KillPrompt", page.c_str(), MAGELIGHT_API::Layer::Popup, {.fullscreen = true});
    if (!view) {
        SKSE::log::warn("Magelight view could not be created");
        return;
    }
    if (ui.v4()->RegisterJSListenerEx(view, "killChoice", OnChoice, nullptr) != MAGELIGHT_API::Result::Ok) {
        SKSE::log::warn("Magelight listener could not be registered");
        view = 0;
        return;
    }
    ui.onClose(view, [](MAGELIGHT_API::ViewId) {
        if (pending) CancelPending("closed or refused", false);
    });
    ui.onError(view, [](MAGELIGHT_API::ViewId, const char*) {
        SKSE::log::warn("Magelight confirmation page failed to load");
        if (pending) CancelPending("page error");
    });
    SKSE::log::info("Magelight KillPrompt registered");
}

bool Magelight_OpenKillPrompt(const Request& request) {
    if (!ui || !view || pending) {
        SKSE::log::warn("Request {}: Magelight unavailable or already pending; cancelled", request.ticket);
        return false;
    }
    pending = request;
    waiting = true;
    const auto result = ui.v4()->RequestUIMode(view, MAGELIGHT_API::kUIModeFlagNoTextEntry | MAGELIGHT_API::kUIModeFlagQueue);
    if (result != MAGELIGHT_API::Result::Ok) {
        SKSE::log::info("Request {}: Magelight focus refused ({})", request.ticket, static_cast<int>(result));
        CancelPending("focus unavailable");
        return false;
    }
    ui.v4()->ShowView(view, true);
    const auto js = std::format("window.showKillPrompt&&window.showKillPrompt('{}')", request.ticket);
    ui.v4()->InvokeJS(view, js.c_str());
    SKSE::log::info("Request {}: Magelight_OpenKillPrompt queued", request.ticket);
    return true;
}

bool Decide(const Request& request) {
    auto* actor = Resolve(request);
    if (!actor) { SKSE::log::info("Request {}: selected target unavailable", request.ticket); return false; }
    const bool essential = actor->IsEssential(); // one protection check, before acting
    SKSE::log::info("Request {}: selected {:08X}, essential={}", request.ticket, request.victim, essential);
    return essential ? Magelight_OpenKillPrompt(request) : ApplyKill(request, false);
}

bool Current(const Classification& request) {
    std::lock_guard lock(stateMutex);
    return ready.load() && generation.load() == request.generation &&
        latestSeen == request.eventId && !waiting.load() && Clock::now() <= request.deadline;
}

void Classify(narrative::Input input, Classification request) {
    if (!Current(request)) return;
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* process = RE::ProcessLists::GetSingleton();
    if (!player || !process || !player->GetParentCell()) return;
    request.cell = player->GetParentCell()->GetFormID();

    struct Candidate { float distance; RE::FormID id; std::string name; };
    std::vector<Candidate> nearby;
    process->ForEachHighActor([&](RE::Actor* actor) {
        if (Nearby(actor, player)) {
            const auto* name = actor->GetDisplayFullName();
            if (name && *name)
                nearby.push_back({actor->GetPosition().GetDistance(player->GetPosition()), actor->GetFormID(), name});
        }
        return RE::BSContainer::ForEachResult::kContinue;
    });
    std::sort(nearby.begin(), nearby.end(), [&](const auto& a, const auto& b) {
        if (a.id == input.listener) return b.id != input.listener;
        if (b.id == input.listener) return false;
        return a.distance < b.distance;
    });
    Json candidates = Json::array();
    std::size_t count = 0;
    for (const auto& actor : nearby) {
        if (++count > 32) break;
        // Don't offer indistinguishable duplicate names without an addressed ref.
        if (actor.id != input.listener) {
            const auto duplicates = std::count_if(nearby.begin(), nearby.end(), [&](const auto& other) {
                return other.name == actor.name && other.id != actor.id;
            });
            if (duplicates > 0) continue;
        }
        candidates.push_back({{"id", actor.id}, {"name", actor.name}, {"addressed", actor.id == input.listener}});
    }
    if (candidates.empty()) {
        SKSE::log::info("Request {}: no uniquely selectable nearby NPCs", request.ticket);
        return;
    }
    if (!Current(request)) return;
    const auto payload = Json{{"player_text", input.text}, {"candidates", candidates}}.dump(-1, ' ', false, Json::error_handler_t::replace);
    SKSE::log::info("Request {}: event {} independent classification; candidates={}, listener={:08X}",
        request.ticket, request.eventId, candidates.size(), input.listener);
    if (!sendPrompt("narrative_kill_decision", "action_evaluation", payload.c_str(),
        [request, candidates = std::move(candidates)](const char* response, int success) {
            if (!Current(request)) {
                SKSE::log::info("Request {}: stale classification ignored", request.ticket);
                return;
            }
            if (success != 1 || !response) {
                SKSE::log::warn("Request {}: SkyrimNet classifier failed (success={})", request.ticket, success);
                return;
            }
            auto choice = narrative::ParseChoice(response, candidates);
            if (!choice) {
                const auto body = Json::parse(response, nullptr, false);
                const bool none = body.is_object() && body.contains("result") && body["result"].is_string() && body["result"] == "none";
                SKSE::log::info("Request {}: classifier {}", request.ticket, none ? "returned none" : "returned invalid result or target");
                return;
            }
            SKSE::log::info("Request {}: classifier selected target {:08X}", request.ticket, *choice);
            SKSE::GetTaskInterface()->AddTask([request, victim = *choice] {
                if (!Current(request)) {
                    SKSE::log::info("Request {}: stale before execution", request.ticket);
                    return;
                }
                Decide(Request{request.generation, request.ticket, request.eventId, request.cell, victim});
            });
        })) {
        SKSE::log::warn("Request {}: SkyrimNet declined to queue classification", request.ticket);
    }
}

void OnEvent(const char* wire) {
    if (!wire || !ready.load()) return;
    try {
        const auto epoch = generation.load();
        const auto event = Json::parse(wire, nullptr, false);
        if (!event.is_object() || event.value("originatingActorFormId", 0u) != 0x14u) return;
        const auto id = event.value("id", std::uint64_t{0});
        if (!id) return;
        {
            std::lock_guard lock(stateMutex);
            if (!ready.load() || epoch != generation.load() || id <= latestSeen) return;
            latestSeen = id;
        }
        auto input = narrative::ParseStoredInput(event, event.value("targetActorFormId", 0u));
        if (!input || waiting.load()) return;
        const Classification request{epoch, nextTicket.fetch_add(1), id, Clock::now() + std::chrono::seconds(30)};
        SKSE::GetTaskInterface()->AddTask([input = std::move(*input), request]() mutable {
            try { Classify(std::move(input), request); }
            catch (const std::exception& e) { SKSE::log::warn("Request {}: classification preparation failed: {}", request.ticket, e.what()); }
        });
    } catch (const std::exception& e) {
        SKSE::log::warn("NarrativeKill input rejected: {}", e.what());
    }
}

void ResetSession(bool isReady) {
    ready = false;
    generation.fetch_add(1);
    CancelPending("save boundary");
    { std::lock_guard lock(stateMutex); latestSeen = 0; }
    ready = isReady;
}

void OnMessage(SKSE::MessagingInterface::Message* message) {
    switch (message->type) {
    case SKSE::MessagingInterface::kDataLoaded: {
        const auto dll = GetModuleHandleW(L"SkyrimNet.dll");
        if (!dll) { SKSE::log::warn("SkyrimNet not loaded; inactive"); break; }
        auto version = reinterpret_cast<GetVersion>(GetProcAddress(dll, "PublicGetVersion"));
        auto registerEvent = reinterpret_cast<RegisterEvent>(GetProcAddress(dll, "PublicRegisterEventCallback"));
        sendPrompt = reinterpret_cast<SendPrompt>(GetProcAddress(dll, "PublicSendCustomPromptToLLM"));
        if (!version || version() < 17 || !registerEvent || !sendPrompt) {
            SKSE::log::warn("Required SkyrimNet API v17+ not available; inactive"); break;
        }
        InitMagelight();
        const auto a = registerEvent("dialogue_player_text", OnEvent);
        const auto b = registerEvent("dialogue_player_stt", OnEvent);
        const auto c = registerEvent("direct_narration", OnEvent);
        registered = a && b && c;
        SKSE::log::info("SkyrimNet API {}: independent classifier registration {}, event callbacks {}/{}/{}",
            version(), registered.load(), a, b, c);
        break;
    }
    case SKSE::MessagingInterface::kPreLoadGame: ResetSession(false); break;
    case SKSE::MessagingInterface::kPostLoadGame:
    case SKSE::MessagingInterface::kNewGame: ResetSession(registered.load()); break;
    default: break;
    }
}
} // namespace

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse, true);
    SKSE::log::info("Narrative Kill loaded (independent narration classifier; one separate request per marked player event)");
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}
