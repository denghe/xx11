#pragma once
#include "xx_curvemovepath.h"

namespace xx {

    CurvePoint CurvePoint::operator+(CurvePoint const& v) const {
        return { pos + v.pos, tension, numSegments };
    }

    CurvePoint CurvePoint::operator-(CurvePoint const& v) const {
        return { pos - v.pos, tension, numSegments };
    }

    CurvePoint CurvePoint::operator*(float v) const {
        return { pos * v, tension, numSegments };
    }

    MovePathPoint& MovePathPoint::operator=(CurvePoint const& v) {
        pos = v.pos;
        return *this;
    }

    void MovePath::Clear() {
        points.clear();
        totalDistance = {};
        loop = {};
    }

    void MovePath::Fill(XY const* ps, size_t len, bool loop) {
        assert(len > 1);
        totalDistance = {};
        this->loop = loop;
        if (ps) {
            points.resize(len);
            for (size_t i = 0; i < len; i++) {
                points[i].pos = ps[i];
            }
        } else {
            assert(len <= points.size());
        }
        for (size_t i = 0; i < len - 1; i++) {
            FillFields(points[i], points[i + 1]);
            totalDistance += points[i].distance;
        }
        if (loop) {
            FillFields(points[len - 1], points[0]);
            totalDistance += points[len - 1].distance;
        } else {
            points[len - 1].distance = {};
            points[len - 1].inc = {};
            points[len - 1].radians = points[len - 2].radians;
        }
    }

    void MovePath::Fill(bool loop) {
        Fill(nullptr, points.size(), loop);
    }

    void MovePath::FillFields(MovePathPoint& p1, MovePathPoint& p2) {
        auto v = p2.pos - p1.pos;
        p1.radians = std::atan2(v.y, v.x);
        p1.inc = { std::cos(p1.radians), std::sin(p1.radians) };
        p1.distance = std::sqrt(v.x * v.x + v.y * v.y);
    }

    void MovePath::FillCurve(bool loop, std::vector<CurvePoint> const& ps) {
        auto len = ps.size();
        assert(len >= 2);

        // Two points form a line.
        if (len == 2) {
            points.emplace_back(MovePathPoint{ ps[0].pos });
            points.emplace_back(MovePathPoint{ ps[1].pos });
        }
        // curve
        else {
            std::vector<CurvePoint> cs;

            // Convert the curve to cubic Bezier segments.
            if (loop) {
                std::vector<CurvePoint> bs;
                bs.reserve(len + 6);
                // Add neighboring points at both ends to close the loop.
                bs.push_back(ps[len - 3]);
                bs.push_back(ps[len - 2]);
                bs.push_back(ps[len - 1]);
                bs.insert(bs.end(), ps.begin(), ps.end());
                bs.push_back(ps[0]);
                bs.push_back(ps[1]);
                bs.push_back(ps[2]);
                CurveToBezier(cs, bs);
                // Remove the extra control points.
                cs.resize(cs.size() - 6);
                cs.erase(cs.begin(), cs.begin() + 9);
            } else {
                CurveToBezier(cs, ps);
            }

            // Sample the cubic Bezier segments into points.
            BezierToPoints(points, cs);

            if (!loop) {
                auto& last = ps.back();
                auto& point = points.emplace_back();
                point.pos = last.pos;
            }
        }
        // fill inc, radians, distance
        Fill(loop);
    }

    void MovePathSteper::Init(Shared<MovePath> mp) {
        this->mp = std::move(mp);
        cursor = {};
        cursorDistance = {};
    }

    MovePathSteper::MoveResult MovePathSteper::MoveToBegin() {
        assert(mp);
        assert(mp->points.size());
        cursor = {};
        cursorDistance = {};
        auto& p = mp->points.front();
        return { .pos = p.pos, .radians = p.radians, .movedDistance = {}, .terminated = false };
    }

    MovePathSteper::MoveResult MovePathSteper::MoveForward(float stepDistance) {
        assert(mp);
        assert(mp->points.size());
        auto& ps = mp->points;
        auto siz = ps.size();
        auto loop = mp->loop;
        auto d = stepDistance;
    LabLoop:
        auto& p = ps[cursor];
        auto left = p.distance - cursorDistance;
        if (d > left) {
            d -= left;
            cursorDistance = 0.f;
            ++cursor;
            if (cursor == siz) {
                if (loop) {
                    cursor = 0;
                } else {
                    cursor = siz - 1;
                    return { .pos = p.pos, .radians = p.radians, .movedDistance = stepDistance - d, .terminated = true };
                }
            }
            goto LabLoop;
        } else {
            cursorDistance += d;
        }
        return { .pos = p.pos + (p.inc * cursorDistance), .radians = p.radians, .movedDistance = stepDistance, .terminated = !mp->loop && cursor == siz - 1 };
    }

#ifdef _MSC_VER
#pragma float_control(precise, on, push)
#endif
    // Sampling counts and targets must retain double precision under /fp:fast.
    void MovePathCache::Init(MovePath const& mp, float stepDistance) {
        assert(std::isfinite(stepDistance) && stepDistance > 0);
        assert(std::isfinite(mp.totalDistance) && mp.totalDistance > stepDistance);
        this->totalDistance = mp.totalDistance;
        this->stepDistance = stepDistance;
        this->loop = mp.loop;
        auto sampleCount = static_cast<size_t>(std::ceil(double(totalDistance) / stepDistance));
        // Loop samples cover [0, totalDistance); open paths also store the exact end.
        // Allocate before borrowing mp so allocation failures cannot release the borrowed pointer.
        points.resize(sampleCount + (loop ? 0 : 1));
        auto maxSampleDistance = std::nextafter(totalDistance, 0.f);

        MovePathSteper mpr;
        mpr.mp.pointer = (MovePath*)&mp;	// Temporarily borrow mp without calling Init(std::move(mp)).
        auto mr = mpr.MoveToBegin();
        points[0] = { mr.pos, mr.radians };
        float previousDistance = 0.f;
        for (size_t i = 1; i < sampleCount; ++i) {
            auto sampleDistance = std::min(static_cast<float>(double(i) * stepDistance), maxSampleDistance);
            mr = mpr.MoveForward(sampleDistance - previousDistance);
            points[i] = { mr.pos, mr.radians };
            previousDistance = sampleDistance;
        }
        if (!loop) {
            auto const& last = mp.points.back();
            points.back() = { last.pos, last.radians };
        }
        mpr.mp.pointer = {};	// Clear the borrowed pointer before mpr is destroyed.
    }
#ifdef _MSC_VER
#pragma float_control(pop)
#endif

    MovePathCachePoint* MovePathCache::Move(float totalDistance) {
        assert(!points.empty());
        assert(std::isfinite(totalDistance) && totalDistance >= 0.f);
        if (loop) {
            if (totalDistance >= this->totalDistance) {
                totalDistance = std::fmod(totalDistance, this->totalDistance);
            }
        } else if (totalDistance >= this->totalDistance) {
            return totalDistance == this->totalDistance ? &points.back() : nullptr;
        }
        auto i = static_cast<size_t>(totalDistance / stepDistance);
        // Floating-point division can round a distance just below the end up one sample.
        return &points[std::min(i, points.size() - 1)];
    }

    template<typename Distance>
    static MovePathCachePoint* MovePathCacheForward(MovePathCache& cache, Distance& cursorDistance, Distance distance) {
        assert(!cache.points.empty());
        assert(std::isfinite(distance) && distance >= 0);
        assert(std::isfinite(cursorDistance) && cursorDistance >= 0);
        auto length = Distance(cache.totalDistance);
        if (cache.loop) {
            assert(cursorDistance < length);
            if (distance >= length) {
                distance = distance == length ? Distance{} : std::fmod(distance, length);
            }
            auto left = length - cursorDistance;
            if (distance >= left) {
                cursorDistance = distance - left;
            } else {
                cursorDistance += distance;
                // Addition may round a value just below totalDistance up to the end.
                if (cursorDistance >= length) cursorDistance = 0;
            }
        } else {
            assert(cursorDistance <= length);
            if (distance > length - cursorDistance) {
                cursorDistance = length;
                return nullptr;
            }
            cursorDistance = std::min(cursorDistance + distance, length);
            if (cursorDistance == length) return &cache.points.back();
        }
        auto i = static_cast<size_t>(cursorDistance / Distance(cache.stepDistance));
        return &cache.points[std::min(i, cache.points.size() - 1)];
    }

    MovePathCachePoint* MovePathCache::MoveForward(float& cursorDistance, float distance) {
        return MovePathCacheForward(*this, cursorDistance, distance);
    }

    MovePathCachePoint* MovePathCache::MoveForward(double& cursorDistance, double distance) {
        return MovePathCacheForward(*this, cursorDistance, distance);
    }

}
