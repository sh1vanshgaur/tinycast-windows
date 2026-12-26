#pragma once
#include "platform.h"
#include <future>
#include <condition_variable>
#include <deque>
#include <set>

namespace tc {
struct Handle {
    HANDLE h = nullptr;
    Handle() = default;
    explicit Handle(HANDLE value) : h(value) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { close(); }
    void close() {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = nullptr;
    }
};
struct Child {
    Handle process, job, input, output;
    std::string pending;
    bool start(const fs::path& exe, Str args);
    bool send(const Str& message, bool framed);
    Str receive(bool framed, const std::atomic<bool>& stop, unsigned timeout = 20000);
    ~Child();
};
struct Response {
    int status = 0;
    std::string body;
    Str session;
};
Response fetch(const Str& url, const Str& body = {}, const Str& extraHeaders = {}, size_t maxSize = 2097152);
bool validEndpoint(const Str& url);
struct ExtensionCommand {
    Str id, bundle, title, command, manifest;
    fs::path exe;
    Str searchUrl{};
    Str setting() const { return L"bundle:" + id.substr(4, id.rfind(L':') - 4); }
};
struct ExtensionSession {
    std::mutex mutex;

    std::deque<Str> input, output;
    std::atomic<bool> stopped{false};
    std::future<void> worker;
    void stop();
    ~ExtensionSession();
    void send(Str data);
};
struct Extensions {
    std::map<Str, ExtensionCommand> commands;
    std::unique_ptr<ExtensionSession> live;
    Items items;
    Str title, screenToken;
    int grid = 0;
    Values form;
    std::map<Str, Table> actions;
    Str pendingReply, selection;
    Values ids;
    int revision = -1;
    bool remoteSearch = false;
    std::unique_ptr<DirectoryWatch> watch;
    std::future<std::vector<ExtensionCommand>> scan;
    bool pending = false;
};
struct ToolApproval {
    std::mutex lock;
    std::condition_variable cv;
    Str server, name, args;
    int decision = 0;
    void respond(bool allow);
};
struct McpConnection {
    Str id, name, destination, args, token, session;
    Child child;
    int sequence = 0;
    Str call(const Str& method, const Str& params, const std::atomic<bool>& stop);
    bool initialize(const std::atomic<bool>& stop);
};
Str toolChat(Reply&, HWND, const Str&, const std::function<Str(const Str&)>&);
struct CloudResult {
    int uploads = 0, downloads = 0, conflicts = 0, failed = 0;
    Str error;
};
struct Cloud {
    fs::path location;
    std::unique_ptr<DirectoryWatch> remote, notes;
    std::future<CloudResult> task;
    std::shared_ptr<std::atomic<bool>> stop;
    Str status;
    bool dirty = false;
};
struct UpdateResult {
    Str message, version, manifest;
    fs::path file;
};
struct Updates {
    std::future<UpdateResult> task;
    UpdateResult staged;
    Str status;
};
struct Language {
    Values labels;
    Str code;
    void load(Str language);
    Str text(const Str& source) const;
};
const Values& languages();
int fixture(const Str& mode);
Str digest(std::string_view bytes);
Str displaySettings(Db& db);
bool applyDisplay(Db& db, const Str& json);
CloudResult mergeCloud(const fs::path& profile, const fs::path& remote, const std::atomic<bool>& stop);
bool validUpdateKey(const Str& key);
using PreviewRelease = std::function<UpdateResult(const Str&, const Str&, const std::string&)>;
bool updateTest(const fs::path& dir, const Str& url, const PreviewRelease& preview);
bool applyUpdate(const UpdateResult& update, const Str& key, const fs::path& target);
}
