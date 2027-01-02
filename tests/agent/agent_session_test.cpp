#include "agent_session.h"

#include <gtest/gtest.h>
#ifndef _WIN32
#include <csignal>
#include <unistd.h>
#endif

#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "json_util.h"

namespace island::agent {
namespace {

#if !defined(_WIN32) && defined(ISLAND_AGENT_FIXTURE_DIR)

// A single-threaded "UI loop": process threads post here and the test pumps.
class TaskLoop {
  public:
    AgentSession::Dispatcher dispatcher() {
        return [this](std::function<void()> task) {
            std::lock_guard<std::mutex> lock(mutex_);
            tasks_.push_back(std::move(task));
            cv_.notify_all();
        };
    }

    // Runs tasks until `done` holds or the deadline passes.
    bool PumpUntil(const std::function<bool()>& done,
                   std::chrono::seconds timeout = std::chrono::seconds(20)) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (!done()) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                if (!cv_.wait_until(lock, deadline, [this] { return !tasks_.empty(); })) {
                    return false;
                }
                task = std::move(tasks_.front());
                tasks_.pop_front();
            }
            task();
        }
        return true;
    }

  private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> tasks_;
};

AgentSessionConfig FakeAgentConfig() {
    AgentSessionConfig config;
    config.command = std::string("python3 ") + ISLAND_AGENT_FIXTURE_DIR + "/fake_acp_agent.py";
    config.cwd = std::filesystem::temp_directory_path();
    config.use_login_shell = false;
    config.mcp_servers = {{.name = "island", .url = "http://127.0.0.1:1/mcp", .bearer_token = "t"}};
    return config;
}

const TranscriptItem* FindKind(const AgentSession& session, TranscriptItem::Kind kind) {
    for (const TranscriptItem& item : session.transcript().items()) {
        if (item.kind == kind) return &item;
    }
    return nullptr;
}

const TranscriptItem* OpenPermission(const AgentSession& session) {
    for (const TranscriptItem& item : session.transcript().items()) {
        if (item.kind == TranscriptItem::Kind::kPermission && item.resolution.empty()) return &item;
    }
    return nullptr;
}

TEST(AgentSessionTest, QueuedPromptRunsOnceTheAgentIsReady) {
    TaskLoop loop;
    int changes = 0;
    AgentSession session(loop.dispatcher(), [&] { ++changes; });
    ASSERT_TRUE(session.Start(FakeAgentConfig())) << session.error();
    // Sent before the handshake finishes: queued, and the UI shows it at once.
    ASSERT_TRUE(session.Send("hello", "Active tab: Docs https://docs.test/"));
    EXPECT_TRUE(session.busy());
    EXPECT_FALSE(session.Send("second"));
    ASSERT_NE(FindKind(session, TranscriptItem::Kind::kUser), nullptr);

    ASSERT_TRUE(loop.PumpUntil([&] { return OpenPermission(session) != nullptr; }));
    EXPECT_EQ(session.pending_permission_count(), 1U);
    EXPECT_EQ(session.agent_name(), "Fake Agent");
    const TranscriptItem* agent = FindKind(session, TranscriptItem::Kind::kAgent);
    ASSERT_NE(agent, nullptr);
    EXPECT_EQ(agent->text, "echo: hello | ctx: Active tab: Docs https://docs.test/");

    session.ResolvePermission(OpenPermission(session)->request_id, std::string("yes"));
    EXPECT_EQ(session.pending_permission_count(), 0U);
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kReady; }));
    const TranscriptItem* tool = FindKind(session, TranscriptItem::Kind::kTool);
    ASSERT_NE(tool, nullptr);
    EXPECT_EQ(tool->status, "completed");
    EXPECT_EQ(FindKind(session, TranscriptItem::Kind::kPermission)->resolution, "Allow");
    EXPECT_FALSE(session.busy());
    EXPECT_GT(changes, 3);

    const auto state = json::Parse(session.StateJson());
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->StringOr("state", ""), "ready");
    EXPECT_EQ(state->StringOr("agent", ""), "Fake Agent");
    EXPECT_GE(state->FindMember("items")->array_val.size(), 4U);
}

TEST(AgentSessionTest, CancelAnswersThePermissionAndStopsTheTurn) {
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    ASSERT_TRUE(session.Start(FakeAgentConfig()));
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kReady; }));
    ASSERT_TRUE(session.Send("go"));
    ASSERT_TRUE(loop.PumpUntil([&] { return OpenPermission(session) != nullptr; }));
    EXPECT_EQ(session.pending_permission_count(), 1U);
    session.Cancel();
    EXPECT_EQ(session.pending_permission_count(), 0U);
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kReady; }));
    EXPECT_EQ(FindKind(session, TranscriptItem::Kind::kTool)->status, "failed");
    EXPECT_EQ(session.transcript().items().back().text, "Stopped.");
}

TEST(AgentSessionTest, AgentCrashSurfacesStderrAndRestartsOnNextSend) {
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    ASSERT_TRUE(session.Start(FakeAgentConfig()));
    ASSERT_TRUE(session.Send("crash"));
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kFailed; }));
    EXPECT_NE(session.error().find("code 3"), std::string::npos) << session.error();
    EXPECT_NE(session.error().find("boom: simulated failure"), std::string::npos);
    EXPECT_FALSE(session.running());

    // The next message relaunches the agent transparently.
    ASSERT_TRUE(session.Send("again"));
    ASSERT_TRUE(loop.PumpUntil([&] { return OpenPermission(session) != nullptr; }));
    session.ResolvePermission(OpenPermission(session)->request_id, std::nullopt);
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kReady; }));
}

TEST(AgentSessionTest, ALateAgentStillGetsTheWaitingMessage) {
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    AgentSessionConfig config = FakeAgentConfig();
    config.command += " --late 1";
    ASSERT_TRUE(session.Start(config));
    ASSERT_TRUE(session.Send("hello"));
    ASSERT_TRUE(loop.PumpUntil([&] { return OpenPermission(session) != nullptr; }));
}

TEST(AgentSessionTest, StopConnectingEndsASilentAgentAndSaysWhy) {
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    AgentSessionConfig config = FakeAgentConfig();
    config.command += " --silent";
    ASSERT_TRUE(session.Start(config));
    ASSERT_TRUE(session.Send("hello"));
    EXPECT_EQ(session.state(), AcpState::kInitializing);
    session.StopConnecting();
    EXPECT_EQ(session.state(), AcpState::kFailed);
    EXPECT_FALSE(session.running());
    EXPECT_FALSE(session.busy());
    EXPECT_EQ(session.error(), "You stopped waiting before the agent connected.");
    EXPECT_TRUE(json::Parse(session.StateJson())->BoolOr("stopped_by_user", false));
}

TEST(AgentSessionTest, StopConnectingLeavesAConnectedAgentAlone) {
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    ASSERT_TRUE(session.Start(FakeAgentConfig()));
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kReady; }));
    session.StopConnecting();
    EXPECT_EQ(session.state(), AcpState::kReady);
    EXPECT_TRUE(session.error().empty());
}

TEST(AgentSessionTest, ARefusedStartShowsWhyAndDoesNotStayBusy) {
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    AgentSessionConfig config = FakeAgentConfig();
    config.command += " --refuse";
    ASSERT_TRUE(session.Start(config));
    ASSERT_TRUE(session.Send("hello"));
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kFailed; }));
    EXPECT_NE(session.error().find("no licence"), std::string::npos) << session.error();
    EXPECT_FALSE(json::Parse(session.StateJson())->BoolOr("stopped_by_user", true));
    EXPECT_FALSE(session.running());
    EXPECT_FALSE(session.busy());
}

// The process id the stand-in wrote, once it has started.
int AgentPid(const std::filesystem::path& pidfile) {
    for (int i = 0; i < 2000; ++i) {
        int pid = 0;
        if (std::ifstream(pidfile) >> pid) return pid;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return 0;
}

TEST(AgentSessionTest, StopDoesNotWaitForAStubbornAgentAndDestructionEndsIt) {
    const std::filesystem::path pidfile =
        std::filesystem::temp_directory_path() / ("island-stubborn-" + std::to_string(::getpid()));
    std::filesystem::remove(pidfile);
    int pid = 0;
    {
        TaskLoop loop;
        AgentSession session(loop.dispatcher(), [] {});
        AgentSessionConfig config = FakeAgentConfig();
        config.command += " --silent --stubborn --pidfile " + pidfile.string();
        ASSERT_TRUE(session.Start(config));
        pid = AgentPid(pidfile);
        ASSERT_GT(pid, 0);
        const auto began = std::chrono::steady_clock::now();
        session.StopConnecting();
        EXPECT_LT(std::chrono::steady_clock::now() - began, std::chrono::milliseconds(500));
        EXPECT_FALSE(session.running());
    }
    EXPECT_NE(::kill(pid, 0), 0);
    std::filesystem::remove(pidfile);
}

TEST(AgentSessionTest, ANewAgentIsNotDisturbedByAStubbornOneStillEnding) {
    const std::filesystem::path pidfile =
        std::filesystem::temp_directory_path() / ("island-old-" + std::to_string(::getpid()));
    std::filesystem::remove(pidfile);
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    AgentSessionConfig old = FakeAgentConfig();
    old.command += " --silent --stubborn --pidfile " + pidfile.string();
    ASSERT_TRUE(session.Start(old));
    const int pid = AgentPid(pidfile);
    ASSERT_GT(pid, 0);
    session.StopConnecting();
    ASSERT_TRUE(session.Start(FakeAgentConfig()));
    ASSERT_TRUE(session.Send("hello"));
    ASSERT_TRUE(loop.PumpUntil([&] { return OpenPermission(session) != nullptr; }));
    EXPECT_EQ(::kill(pid, 0), 0);  // the old one is still being ended
    // Past the SIGKILL, so that whatever it said has been delivered.
    ASSERT_FALSE(loop.PumpUntil([] { return false; }, std::chrono::seconds(5)));
    EXPECT_EQ(session.transcript().ToJson().find("from the old agent"), std::string::npos);
    EXPECT_TRUE(session.error().empty()) << session.error();
    std::filesystem::remove(pidfile);
}

TEST(AgentSessionTest, EachAgentStartGetsItsOwnKey) {
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    AgentSessionConfig config = FakeAgentConfig();
    int issued = 0;
    int revoked = 0;
    config.mcp_servers[0].issue_token = [&] { return "key-" + std::to_string(++issued); };
    config.mcp_servers[0].revoke_token = [&] { ++revoked; };
    ASSERT_TRUE(session.Start(config));
    EXPECT_EQ(issued, 1);
    EXPECT_EQ(revoked, 0);
    session.StopConnecting();
    EXPECT_EQ(revoked, 1);  // at once, not when the process has ended
    ASSERT_TRUE(session.Send("hello"));
    EXPECT_EQ(issued, 2);
    ASSERT_TRUE(loop.PumpUntil([&] { return OpenPermission(session) != nullptr; }));
    session.NewChat();
    EXPECT_EQ(revoked, 2);
    EXPECT_EQ(issued, 3);
}

TEST(AgentSessionTest, NewChatClearsTheTranscriptAndBadCommandsReportErrors) {
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    ASSERT_TRUE(session.Start(FakeAgentConfig()));
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kReady; }));
    session.NewChat();
    EXPECT_TRUE(session.transcript().items().empty());
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kReady; }));

    AgentSessionConfig missing = FakeAgentConfig();
    missing.command = "island-definitely-missing-agent --acp";
    EXPECT_FALSE(session.Start(missing));
    EXPECT_EQ(session.state(), AcpState::kFailed);
    EXPECT_NE(session.error().find("island-definitely-missing-agent"), std::string::npos);

    AgentSessionConfig blank = FakeAgentConfig();
    blank.command = "   ";
    EXPECT_FALSE(session.Start(blank));
    EXPECT_NE(session.error().find("No agent command is set"), std::string::npos);
}

TEST(AgentSessionTest, SwitchingAgentsRestartsOnlyARunningAgent) {
    TaskLoop loop;
    AgentSession session(loop.dispatcher(), [] {});
    AgentSessionConfig first = FakeAgentConfig();
    first.provider_id = "claude";
    first.provider_name = "Claude Code";
    // Idle: the switch only adopts the config; nothing launches.
    EXPECT_FALSE(session.SwitchAgent(first));
    EXPECT_FALSE(session.running());
    EXPECT_EQ(session.agent_name(), "Claude Code");
    EXPECT_EQ(json::Parse(session.StateJson())->StringOr("provider", ""), "claude");

    ASSERT_TRUE(session.Send("hello"));
    ASSERT_TRUE(loop.PumpUntil([&] { return OpenPermission(session) != nullptr; }));
    ASSERT_FALSE(session.transcript().items().empty());

    // Running: the old agent stops, the conversation clears, and the new one
    // launches with the new config.
    AgentSessionConfig second = FakeAgentConfig();
    second.provider_id = "custom";
    second.provider_name = "Custom command";
    EXPECT_TRUE(session.SwitchAgent(second));
    EXPECT_TRUE(session.running());
    EXPECT_TRUE(session.transcript().items().empty());
    EXPECT_FALSE(session.busy());
    EXPECT_EQ(session.config().provider_id, "custom");
    ASSERT_TRUE(loop.PumpUntil([&] { return session.state() == AcpState::kReady; }));

    // A failed agent is not running: switching clears the error and waits.
    AgentSessionConfig missing = FakeAgentConfig();
    missing.command = "island-definitely-missing-agent --acp";
    EXPECT_FALSE(session.Start(missing));
    EXPECT_FALSE(session.error().empty());
    EXPECT_FALSE(session.SwitchAgent(first));
    EXPECT_TRUE(session.error().empty());
    EXPECT_EQ(session.state(), AcpState::kIdle);
}

#endif

TEST(AgentSessionTest, DevPromptUsesContextForTheThreadFixture) {
    AgentSession session([](std::function<void()> task) { task(); }, [] {});
    session.AddDevUserPrompt("Compare the espresso grinders on my list");
    const auto parsed = json::Parse(session.transcript().ToJson());
    ASSERT_TRUE(parsed.has_value());
    ASSERT_EQ(parsed->array_val.size(), 1U);
    const json::Value* context = parsed->array_val[0].FindMember("context");
    ASSERT_NE(context, nullptr);
    EXPECT_EQ(context->StringOr("title", ""), "Example Domain");
    EXPECT_GT(context->StringOr("selection", "").size(), 80U);
}

TEST(AgentSessionTest, DevReadyReadsReadyWithoutStartingAnAgent) {
    AgentSession session([](std::function<void()> task) { task(); }, [] {});
    session.SetDevReady();
    EXPECT_EQ(session.state(), AcpState::kReady);
    EXPECT_EQ(session.StatusText(), "Ready");
    EXPECT_FALSE(session.busy());
    EXPECT_FALSE(session.running());
}

TEST(AgentSessionTest, LaunchArgvUsesTheLoginShellOrSplitsTheCommand) {
    AgentSessionConfig config;
    config.command = "npx -y \"@scope/agent acp\"";
    config.use_login_shell = false;
    EXPECT_EQ(AgentSession::LaunchArgv(config),
              (std::vector<std::string>{"npx", "-y", "@scope/agent acp"}));
#if !defined(_WIN32)
    config.use_login_shell = true;
    const std::vector<std::string> argv = AgentSession::LaunchArgv(config);
    ASSERT_EQ(argv.size(), 3U);
    EXPECT_EQ(argv[1], "-lc");
    EXPECT_EQ(argv[2], "exec npx -y \"@scope/agent acp\"");
#endif
    // Unbalanced quotes never reach a shell or a process.
    config.command = "\"unbalanced";
    EXPECT_TRUE(AgentSession::LaunchArgv(config).empty());
    config.use_login_shell = false;
    EXPECT_TRUE(AgentSession::LaunchArgv(config).empty());
}

}  // namespace
}  // namespace island::agent
