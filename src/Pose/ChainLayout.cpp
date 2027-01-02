#include "Pose/ChainLayout.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
using namespace APM;
using namespace APM::Pose::ChainLayout;

constexpr float MinReach = 0.125f; // m: panels of a skirt or jacket are 4-12 cm apart, its front and back 25
constexpr float MaxReach = 0.18f;
constexpr float RowHeight = 0.065f; // m: clothes this much higher or lower are another row (jacket rows: 8 cm)
constexpr float PairDistance = 0.08f; // farther apart, a left / right pair is not connected directly

float Median(std::vector<float> aValues)
{
    if (aValues.empty())
    {
        return 0.f;
    }
    const auto middle = aValues.begin() + static_cast<std::ptrdiff_t>(aValues.size() / 2);
    std::nth_element(aValues.begin(), middle, aValues.end());
    return *middle;
}

float Spacing(const Chain& aChain)
{
    const size_t n = aChain.members.size();
    return n < 2 ? 0.f : (aChain.members.back().length - aChain.members.front().length) / static_cast<float>(n - 1);
}

// The bone of aTo at the height of a bone of aFrom: the same place when both have as many bones, else the same length
// down the chain. -1 when aTo does not reach there. First bones only match first bones.
int32_t Match(const Chain& aFrom, size_t aMember, const Chain& aTo)
{
    const Member& from = aFrom.members[aMember];
    if (aFrom.members.size() == aTo.members.size() && aTo.members[aMember].bends == from.bends)
    {
        return static_cast<int32_t>(aMember);
    }
    int32_t best = -1;
    float bestDifference = 0.75f * std::max(Spacing(aFrom), Spacing(aTo)) + 0.01f;
    for (size_t i = 0; i < aTo.members.size(); ++i)
    {
        const float difference = std::abs(aTo.members[i].length - from.length);
        if (aTo.members[i].bends == from.bends && difference <= bestDifference)
        {
            best = static_cast<int32_t>(i);
            bestDifference = difference;
        }
    }
    return best;
}

Math::Vec3 Direction(const Chain& aChain)
{
    const Math::Vec3 along = aChain.members.back().position - aChain.members.front().position;
    return Math::Length(along) > 0.01f ? Math::Normalize(along) : Math::Vec3{0.f, 0.f, -1.f};
}

// Distance between two chains (median over their matching bones), or a negative value when one is above the other (the
// rows of a jacket are separate chains) rather than beside it.
float Distance(const Chain& aFirst, const Chain& aSecond)
{
    std::vector<float> distances;
    std::vector<float> slopes;
    std::vector<float> heights;
    const auto collect = [&](const Chain& aFrom, const Chain& aTo)
    {
        const Math::Vec3 direction = Direction(aFrom);
        for (size_t i = 0; i < aFrom.members.size(); ++i)
        {
            const int32_t j = Match(aFrom, i, aTo);
            if (j < 0)
            {
                continue;
            }
            const Math::Vec3 between = aTo.members[static_cast<size_t>(j)].position - aFrom.members[i].position;
            const float distance = Math::Length(between);
            distances.push_back(distance);
            // Clothes hang: one piece above another counts as above whatever way its bones point.
            const float above = std::max(std::abs(Math::Dot(between, direction)), aFrom.hair ? 0.f : std::abs(between.z));
            slopes.push_back(distance > 1e-4f ? above / distance : 0.f);
            heights.push_back(above);
        }
    };
    collect(aFirst, aSecond);
    collect(aSecond, aFirst);
    if (distances.empty() || Median(slopes) > (aFirst.hair ? 0.8f : 0.55f) ||
        (!aFirst.hair && Median(heights) > RowHeight))
    {
        return -1.f;
    }
    return Median(distances);
}
} // namespace

namespace APM::Pose::ChainLayout
{
void Link(std::vector<Chain>& aChains, const std::function<std::string(const std::string&)>& aOtherSide)
{
    const size_t n = aChains.size();
    std::vector<float> distances(n * n, -1.f);
    std::vector<float> nearest(n, 0.f); // distance to the closest chain: how far apart these chains are made
    for (size_t a = 0; a < n; ++a)
    {
        aChains[a].links.clear();
        for (size_t b = a + 1; b < n; ++b)
        {
            if (!aChains[a].members.empty() && !aChains[b].members.empty())
            {
                distances[a * n + b] = distances[b * n + a] = Distance(aChains[a], aChains[b]);
            }
        }
    }
    for (size_t a = 0; a < n; ++a)
    {
        float closest = -1.f;
        for (size_t b = 0; b < n; ++b)
        {
            const float distance = distances[a * n + b];
            if (distance >= 0.f && (closest < 0.f || distance < closest))
            {
                closest = distance;
            }
        }
        nearest[a] = std::max(closest, 0.f);
    }
    for (size_t a = 0; a < n; ++a)
    {
        for (size_t b = 0; b < n; ++b)
        {
            const float distance = distances[a * n + b];
            const float reach = std::clamp(1.6f * std::max(nearest[a], nearest[b]), MinReach, MaxReach);
            if (distance < 0.f || distance > reach ||
                (distance > PairDistance && aOtherSide(aChains[a].name) == aChains[b].name))
            {
                continue;
            }
            aChains[a].links.push_back(b);
        }
    }
}

std::vector<Follower> Followers(const std::vector<Chain>& aChains, size_t aChain, size_t aMember, Mode aMode)
{
    std::vector<Follower> out;
    if (aMode == Mode::Single || aChain >= aChains.size() || aMember >= aChains[aChain].members.size())
    {
        return out;
    }
    // Connected chains, with the number of steps to get there.
    std::vector<int32_t> steps(aChains.size(), -1);
    std::vector<size_t> found{aChain};
    steps[aChain] = 0;
    for (size_t i = 0; i < found.size(); ++i)
    {
        for (const size_t next : aChains[found[i]].links)
        {
            if (steps[next] < 0)
            {
                steps[next] = steps[found[i]] + 1;
                found.push_back(next);
            }
        }
    }

    const Math::Vec3 origin = aChains[aChain].members[aMember].position;
    struct Candidate
    {
        int32_t part;
        Math::Vec3 offset;
        float distance;
    };
    std::vector<Candidate> candidates;
    for (size_t i = 1; i < found.size(); ++i)
    {
        const int32_t match = Match(aChains[aChain], aMember, aChains[found[i]]);
        if (match < 0)
        {
            continue;
        }
        const Member& member = aChains[found[i]].members[static_cast<size_t>(match)];
        if (aMode == Mode::All)
        {
            out.push_back({member.part, 1.f});
        }
        else if (steps[found[i]] <= 2)
        {
            const Math::Vec3 offset = member.position - origin;
            candidates.push_back({member.part, offset, Math::Length(offset)});
        }
    }
    // Nearby: the two closest on each side of the bone.
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.distance < b.distance; });
    constexpr float weights[] = {0.75f, 0.25f};
    size_t count[2] = {0, 0};
    for (const auto& candidate : candidates)
    {
        const size_t side = Math::Dot(candidate.offset, candidates.front().offset) < 0.f ? 1 : 0;
        if (count[side] < std::size(weights))
        {
            out.push_back({candidate.part, weights[count[side]++]});
        }
    }
    return out;
}
} // namespace APM::Pose::ChainLayout
