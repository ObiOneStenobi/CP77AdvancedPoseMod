#include "Game/ObjectGuard.hpp"

#include "Core/Log.hpp"
#include "Core/Runtime.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_set>

namespace
{
using Clock = std::chrono::steady_clock;

// The crashes seen came 0.1-0.2 s after the creation, as the object entered the scene.
constexpr auto SeenFor = std::chrono::milliseconds(500);
constexpr auto WaitedAtMost = std::chrono::milliseconds(3500); // it never appeared (the panel gives up after 3 s)

std::mutex g_mutex;
std::unordered_set<std::string> g_crashed; // keys
std::unordered_set<std::string> g_good;    // keys created in this session without trouble
std::string g_pending;                     // key being watched ("" none)
Clock::time_point g_begun;
Clock::time_point g_seen;
bool g_wasSeen = false;
bool g_wasCreated = false;
std::string g_notice;

std::filesystem::path PendingFile()
{
    return APM::GetRuntime().pluginDir / L"object_being_created.txt";
}

std::filesystem::path CrashedFile()
{
    return APM::GetRuntime().pluginDir / L"objects_that_crashed.txt";
}

// "item <record>" or "scene <path>" (lower case, backslashes).
std::string Key(uint64_t aRecord, const std::string& aName)
{
    if (aRecord != 0)
    {
        return "item " + std::to_string(aRecord);
    }
    std::string path = aName;
    std::transform(path.begin(), path.end(), path.begin(),
                   [](unsigned char c) { return c == '/' ? '\\' : static_cast<char>(std::tolower(c)); });
    return "scene " + path;
}

// A line of the files: the key, then the name after a tab.
bool ReadLine(std::istream& aFile, std::string& aKey, std::string& aName)
{
    std::string line;
    while (std::getline(aFile, line))
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
        {
            line.pop_back();
        }
        const size_t tab = line.find('\t');
        aKey = line.substr(0, tab);
        aName = tab == std::string::npos ? std::string() : line.substr(tab + 1);
        if (aKey.starts_with("item ") || aKey.starts_with("scene "))
        {
            return true;
        }
    }
    return false;
}

void EndLocked(bool aGood)
{
    if (g_pending.empty())
    {
        return;
    }
    if (aGood)
    {
        g_good.insert(g_pending);
    }
    g_pending.clear();
    std::error_code ec;
    std::filesystem::remove(PendingFile(), ec);
}

void UpdateLocked()
{
    const auto now = Clock::now();
    if (!g_pending.empty() && ((g_wasSeen && now - g_seen >= SeenFor) || now - g_begun >= WaitedAtMost))
    {
        EndLocked(g_wasSeen && g_wasCreated);
    }
}
} // namespace

namespace APM::ObjectGuard
{
void Load()
{
    std::scoped_lock lock(g_mutex);
    std::string key;
    std::string name;
    {
        std::ifstream file(CrashedFile());
        while (ReadLine(file, key, name))
        {
            g_crashed.insert(key);
        }
    }
    bool found = false;
    {
        std::ifstream file(PendingFile());
        found = ReadLine(file, key, name);
    }
    if (found && g_crashed.insert(key).second)
    {
        std::ofstream file(CrashedFile(), std::ios::app);
        file << key << '\t' << name << '\n';
        g_notice = name.empty() ? key : name;
        Log::Warn("Objects: the game closed while creating %s (%s): left out from now on (objects_that_crashed.txt)",
                  g_notice.c_str(), key.c_str());
    }
    std::error_code ec;
    std::filesystem::remove(PendingFile(), ec);
    if (!g_crashed.empty())
    {
        Log::Info("Objects: %zu left out because they closed the game", g_crashed.size());
    }
}

bool Crashed(uint64_t aRecord, const std::string& aName)
{
    std::scoped_lock lock(g_mutex);
    return !g_crashed.empty() && g_crashed.contains(Key(aRecord, aName));
}

bool TryBegin(uint64_t aRecord, const std::string& aName)
{
    std::scoped_lock lock(g_mutex);
    UpdateLocked();
    const std::string key = Key(aRecord, aName);
    if (g_good.contains(key) || key == g_pending)
    {
        return true;
    }
    if (!g_pending.empty())
    {
        return false;
    }
    {
        // Closed at once: the file must be there if the game closes in the next moments.
        std::ofstream file(PendingFile(), std::ios::trunc);
        file << key << '\t' << aName << '\n';
    }
    g_pending = key;
    g_begun = Clock::now();
    g_wasSeen = false;
    return true;
}

void Seen(uint64_t aRecord, const std::string& aName, bool aCreated)
{
    std::scoped_lock lock(g_mutex);
    if (!g_pending.empty() && !g_wasSeen && g_pending == Key(aRecord, aName))
    {
        g_wasSeen = true;
        g_wasCreated = aCreated;
        g_seen = Clock::now();
    }
}

void Update()
{
    std::scoped_lock lock(g_mutex);
    UpdateLocked();
}

void Clear()
{
    std::scoped_lock lock(g_mutex);
    EndLocked(false);
}

std::string TakeNotice()
{
    std::scoped_lock lock(g_mutex);
    std::string notice;
    notice.swap(g_notice);
    return notice;
}
} // namespace APM::ObjectGuard
