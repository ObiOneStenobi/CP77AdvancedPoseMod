#include "Game/ObjectTest.hpp"

#include "Core/Config.hpp"
#include "Core/Log.hpp"
#include "Core/Runtime.hpp"
#include "Game/SceneProps.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <unordered_set>

// Lines of probe\objects_test.txt (tab separated): "group" before each group, "start <key> <item name>",
// "done <key> <result>", "crash <key>", "cancel <key>". Keys: a scene prop's path or "item <record>".
namespace
{
bool g_loaded = false;
std::vector<std::string> g_queue;        // scene props still to test, the last one first
std::vector<std::string> g_alone;        // started in a group that closed the game: one at a time, the last one first
std::unordered_set<std::string> g_known; // tested, or closed the game
std::vector<std::string> g_group;        // being tested ("" once its result is written)
size_t g_total = 0;                      // scene props in the list
size_t g_sceneDone = 0;
size_t g_itemsDone = 0;
size_t g_crashes = 0;

std::filesystem::path ProbeDir()
{
    return APM::GetRuntime().pluginDir / L"probe";
}

void Write(const std::string& aText)
{
    std::ofstream file(ProbeDir() / L"objects_test.txt", std::ios::app);
    file << aText; // closed at once: it must be there if the game closes in the next moments
}

bool IsItem(const std::string& aKey)
{
    return aKey.starts_with("item ");
}

// Tested (or closed the game): not again.
void Know(const std::string& aKey, bool aCrash)
{
    if (!g_known.insert(aKey).second)
    {
        return;
    }
    ++(IsItem(aKey) ? g_itemsDone : g_sceneDone);
    g_crashes += aCrash ? 1 : 0;
}

void ReadJournal()
{
    std::ifstream file(ProbeDir() / L"objects_test.txt");
    std::vector<std::string> open;  // started, no result, in earlier groups
    std::vector<std::string> group; // the last group's
    std::string line;
    while (std::getline(file, line))
    {
        if (line == "group")
        {
            open.insert(open.end(), group.begin(), group.end());
            group.clear();
            continue;
        }
        const size_t tab = line.find('\t');
        if (tab == std::string::npos)
        {
            continue;
        }
        const std::string what = line.substr(0, tab);
        const size_t end = line.find('\t', tab + 1);
        const std::string key = line.substr(tab + 1, end == std::string::npos ? end : end - tab - 1);
        std::erase(open, key);
        std::erase(group, key);
        if (what == "start")
        {
            group.push_back(key);
        }
        else if (what == "done" || what == "crash")
        {
            Know(key, what == "crash");
        }
    }
    if (group.size() == 1)
    {
        // Alone when the game closed.
        Write("crash\t" + group[0] + "\n");
        Know(group[0], true);
        APM::Log::Warn("Object test: %s closed the game", group[0].c_str());
        group.clear();
    }
    open.insert(open.end(), group.begin(), group.end());
    std::erase_if(open, [](const std::string& aKey) { return IsItem(aKey); }); // always alone: never left open
    g_alone = std::move(open);
}

void Load()
{
    if (g_loaded)
    {
        return;
    }
    g_loaded = true;
    std::error_code ec;
    std::filesystem::create_directories(ProbeDir(), ec);
    ReadJournal();
    std::vector<std::string> list;
    std::ifstream file(ProbeDir() / L"objects_test_list.txt");
    for (std::string line; std::getline(file, line);)
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
        {
            line.pop_back();
        }
        if (!line.empty())
        {
            list.push_back(line);
        }
    }
    if (list.empty())
    {
        for (size_t i = 0; i < APM::SceneProps::Count(); ++i)
        {
            list.push_back(APM::SceneProps::Path(i));
        }
    }
    g_total = list.size();
    const std::unordered_set<std::string> alone(g_alone.begin(), g_alone.end());
    for (auto& path : list)
    {
        if (!g_known.contains(path) && !alone.contains(path))
        {
            g_queue.push_back(std::move(path));
        }
    }
    std::reverse(g_queue.begin(), g_queue.end());
    std::reverse(g_alone.begin(), g_alone.end());
    APM::Log::Info("Object test: %zu scene objects, %zu to test, %zu of them one at a time, %zu closed the game so far",
                   g_total, g_queue.size() + g_alone.size(), g_alone.size(), g_crashes);
}

void Start(const std::string& aName)
{
    std::string text = "group\n";
    for (const auto& key : g_group)
    {
        text += "start\t" + key + (aName.empty() ? "" : "\t" + aName) + "\n";
    }
    Write(text);
}
} // namespace

namespace APM::ObjectTest
{
bool Enabled()
{
    return Config::Get().probeTestObjects;
}

const std::vector<std::string>& NextGroup(size_t aMax)
{
    Load();
    g_group.clear();
    if (!g_alone.empty())
    {
        g_group.push_back(g_alone.back());
        g_alone.pop_back();
    }
    else
    {
        while (g_group.size() < aMax && !g_queue.empty())
        {
            g_group.push_back(g_queue.back());
            g_queue.pop_back();
        }
    }
    if (!g_group.empty())
    {
        Start("");
    }
    return g_group;
}

const std::vector<std::string>& Group()
{
    return g_group;
}

bool BeginItem(uint64_t aRecord, const std::string& aName)
{
    Load();
    const std::string key = "item " + std::to_string(aRecord);
    if (g_known.contains(key))
    {
        return false;
    }
    g_group.assign(1, key);
    std::string name = aName;
    std::replace(name.begin(), name.end(), '\n', ' ');
    Start(name);
    return true;
}

void Result(size_t aIndex, const std::string& aResult)
{
    if (aIndex >= g_group.size() || g_group[aIndex].empty())
    {
        return;
    }
    Write("done\t" + g_group[aIndex] + "\t" + aResult + "\n");
    Know(g_group[aIndex], false);
    g_group[aIndex].clear();
}

void Cancel()
{
    std::string text;
    for (const auto& key : g_group)
    {
        if (key.empty())
        {
            continue;
        }
        text += "cancel\t" + key + "\n";
        if (!IsItem(key))
        {
            g_queue.push_back(key);
        }
    }
    g_group.clear();
    if (!text.empty())
    {
        Write(text);
    }
}

std::string Progress()
{
    return "scene objects " + std::to_string(g_sceneDone) + " / " + std::to_string(g_total) + ", items " +
           std::to_string(g_itemsDone) + ", closed the game " + std::to_string(g_crashes);
}
} // namespace APM::ObjectTest
