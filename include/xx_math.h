#pragma once
#include "xx_prims.h"
#include "xx_rnd.h"

namespace xx {

    inline static constexpr float gPI{ (float)M_PI }, gNPI{ -gPI }, g2PI{ gPI * 2 }, gPI_2{ gPI / 2 };
    inline static constexpr float gSQRT2{ 1.414213562373095f }, gSQRT2_1{ 0.7071067811865475f };


    bool IsIntersect_BoxBoxI(XYi aPos, XYi aSize, XYi bPos, XYi bSize);

    bool IsIntersect_BoxBoxF(XY b1minXY, XY b1maxXY, XY b2minXY, XY b2maxXY);

    bool IsIntersect_BoxPointF(XY b1minXY, XY b1maxXY, XY p);

    float CalcBounce(float x);

    XY GetRndPosDoughnut(Rnd& rnd_, float maxRadius_, float safeRadius_ = 0.f, float radiansFrom_ = -M_PI, float radiansTo_ = M_PI);

    inline void RGBtoHSV(float& fR, float& fG, float fB, float& fH, float& fS, float& fV);

    void HSVtoRGB(float& fR, float& fG, float& fB, float& fH, float& fS, float& fV);

    RGBA8 GetRandomColor(Rnd& rnd, RGBA8 refColor_);

    XY RotatePoint(XY d, float radians);

    // return std::atan2f(d_.y, d_.x);
    float Atan2(XY d_);

    float AngleGap(float tar, float cur);

    // Interpolate from cur toward tar at the given rate.
    // Return the new value of cur.
    // todo: verify
    float AngleLerpByRate(float tar, float cur, float rate);

    /*
        * linear example:

        auto bak = radians;
        radians = xx::RotateControl::LerpAngleByFixed(targetRadians, radians, frameMaxChangeRadian);
        auto rd = bak - radians;
        if (rd >= xx::gPI)
        {
            rd -= xx::g2PI;
        }
        else if (rd < xx::gNPI)
        {
            rd += xx::g2PI;
        }
        auto radiansStep = rd / n;
    */
    // Move cur toward tar by a fixed angular step, in radians.
    // Return the new value of cur.
    float AngleLerpByFixed(float tar, float cur, float a);

    // Move cur toward tar by at most a radians.
    // return true: cur == tar
    bool AngleStep(float& cur, float tar, float a);

    // Constrain angle a to the angular interval defined by from and to.
    // Return false if a is unchanged.
    bool AngleLimit(float& a, float from, float to);

    // xy.from is the minimum corner; xy.to is the maximum corner.
    bool BounceCircleIfIntersectsBox(FromTo<XY> const& xy, float radius, float speed, XY& inc, XY& newPos);

    // for slider
    int32_t Double01ToInt(double num_, int32_t min_, int32_t max_);

    // for slider
    double IntToDouble01(int32_t num, int32_t min_, int32_t max_);
}
