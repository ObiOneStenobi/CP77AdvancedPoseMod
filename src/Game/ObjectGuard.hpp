#pragma once

#include <cstdint>
#include <string>

// Objects that close the game when they are created (scene props and items in hand). Before an object not seen yet in
// this session is created, it is written to object_being_created.txt; the file goes away once the object has been in
// the scene for a moment. Still there at the next start = the game closed while creating it: the object is added to
// objects_that_crashed.txt and never offered or created again (deleting its line there offers it again).
// An object is an item (its record number, aName only for the messages) or a scene prop (record 0, aName its path).
namespace APM::ObjectGuard
{
// Game start: the object the last session was creating when it closed, if any.
void Load();
bool Crashed(uint64_t aRecord, const std::string& aName);
// The object is about to be created. False while another one is being watched (one at a time, so the culprit is
// known): try again at the next update.
bool TryBegin(uint64_t aRecord, const std::string& aName);
// It is in the scene: watched for a moment more, then known as good for this session. aCreated false = taken away
// before it appeared: the watch ends soon too, but the object will be watched again.
void Seen(uint64_t aRecord, const std::string& aName, bool aCreated);
// Every update: ends the watch in time.
void Update();
// Leaving Photo Mode or the game: nothing is being created any more.
void Clear();
// The name of the object left out at this start, once ("" none).
std::string TakeNotice();
} // namespace APM::ObjectGuard
