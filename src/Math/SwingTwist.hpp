#pragma once

#include "Math/Quat.hpp"
#include "Math/Vec3.hpp"

#include <algorithm>
#include <array>
#include <cmath>

// A joint rotation as a swing (rotation vector on the two bend axes) after a twist around the bone's own axis, in
// degrees: {bend1, bend2, twist}. Unlike Euler angles it has no jump at 90 degrees of the second bend, only at 180.
namespace APM::Math
{
// aBend1, aBend2, aTwist: orthonormal, either handedness.
inline std::array<float, 3> ToSwingTwist(const Quat& q, const Vec3& aBend1, const Vec3& aBend2, const Vec3& aTwist)
{
    constexpr float RadToDeg = 57.29577951308232f;
    const float along = q.i * aTwist.x + q.j * aTwist.y + q.k * aTwist.z;
    const float length = std::sqrt(q.r * q.r + along * along);
    Quat twist{0.f, 0.f, 0.f, 1.f};
    if (length > 1e-6f) // half a turn of swing: any twist fits
    {
        twist = {aTwist.x * along / length, aTwist.y * along / length, aTwist.z * along / length, q.r / length};
    }
    Quat swing = Mul(q, Conjugate(twist));
    if (swing.r < 0.f)
    {
        swing = {-swing.i, -swing.j, -swing.k, -swing.r};
    }
    const Vec3 axis{swing.i, swing.j, swing.k};
    const float sine = Length(axis);
    const float angle = 2.f * std::atan2(sine, swing.r) * RadToDeg;
    const float scale = sine > 1e-6f ? angle / sine : 0.f;
    float turn = 2.f * std::atan2(length > 1e-6f ? along / length : 0.f, twist.r) * RadToDeg;
    turn = turn > 180.f ? turn - 360.f : turn < -180.f ? turn + 360.f : turn;
    return {Dot(axis, aBend1) * scale, Dot(axis, aBend2) * scale, turn};
}

inline Quat FromSwingTwist(const std::array<float, 3>& aAngles, const Vec3& aBend1, const Vec3& aBend2, const Vec3& aTwist)
{
    const Vec3 vector = aBend1 * aAngles[0] + aBend2 * aAngles[1];
    const float angle = Length(vector);
    const Quat swing = angle > 1e-5f ? FromAxisAngle(vector, DegToRad(angle)) : Quat{0.f, 0.f, 0.f, 1.f};
    return Normalize(Mul(swing, FromAxisAngle(aTwist, DegToRad(aAngles[2]))));
}
} // namespace APM::Math
