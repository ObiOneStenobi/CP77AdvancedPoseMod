#pragma once

#include "Math/Vec3.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Which hair / clothing chains hang side by side (the panels of a skirt, the locks of a hairstyle), measured on the
// rest pose of their skeleton: editing a bone can take along the bones at the same height in the chains next to it.
// The front and the back of a split skirt are far apart, so they stay separate.
namespace APM::Pose::ChainLayout
{
struct Member
{
    int32_t part = -1;      // catalog index
    Math::Vec3 position{};  // rest pose, model space
    float length = 0.f;     // along the chain, from its first bone
    bool bends = false;     // moving it bends the chain above it (false: first bone of the chain)
};

struct Chain
{
    std::string name; // first bone
    bool hair = false;
    std::vector<Member> members; // from the top down
    std::vector<size_t> links;   // chains next to it (filled by Link)
};

enum class Mode : int32_t
{
    All = 0,    // every connected chain, all the same
    Nearby = 1, // two on each side, less and less
    Single = 2,
};

struct Follower
{
    int32_t part = -1;
    float weight = 0.f; // share of the movement (0-1)
};

// aOtherSide: the name with left / right swapped, "" if it has no side. The two sides of a pair (the front edges of an
// open jacket, two earrings) are connected only through the chains between them.
void Link(std::vector<Chain>& aChains, const std::function<std::string(const std::string&)>& aOtherSide);

// The bones that follow bone aMember of chain aChain (not itself).
std::vector<Follower> Followers(const std::vector<Chain>& aChains, size_t aChain, size_t aMember, Mode aMode);
} // namespace APM::Pose::ChainLayout
