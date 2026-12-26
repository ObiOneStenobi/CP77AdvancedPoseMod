#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// In-game test of every object the panel offers ([Probe] TestObjects=1, hidden option): the panel creates and removes
// them on its own, scene props in groups, then the items one at a time. Every step is written at once to
// probe\objects_test.txt, so after a crash the test goes on from there: the objects of a group that closed the game are
// tried again one at a time, and the one alone when it closes is the culprit ("crash" in the file).
// probe\objects_test_list.txt (one .ent path per line), when there is one, is tested instead of the panel's list.
namespace APM::ObjectTest
{
bool Enabled();
// The next group of scene props to create (at most aMax; one alone after a crash), written as started. Empty when all
// were tested.
const std::vector<std::string>& NextGroup(size_t aMax);
const std::vector<std::string>& Group();
// An item is about to be tried: false when it was tested already (or closed the game).
bool BeginItem(uint64_t aRecord, const std::string& aName);
// What came of an object of the current group (index), or of the item (0).
void Result(size_t aIndex, const std::string& aResult);
// Photo Mode left in the middle: the current group will be tested again.
void Cancel();
std::string Progress();
} // namespace APM::ObjectTest
