#pragma once
#include "runtime.h"
#include <map>
#include <spine/spine.h>

namespace gpu38 {
// SkeletonBinary discards control points after constructing its CPU curve table.
// Capture the original key data during parsing, before that conversion.
struct BinaryTracks {
    std::map<spine::Timeline *, std::vector<Key>> frames;
    static inline thread_local BinaryTracks *active = nullptr;
    std::unique_ptr<spine::SkeletonData> parse(spine::Atlas &atlas, std::string_view bytes) {
        spine::SkeletonBinary parser(&atlas);
        struct Reset {
            ~Reset() { active = nullptr; }
        } reset;
        active = this;
        std::unique_ptr<spine::SkeletonData> data(
            parser.readSkeletonData(reinterpret_cast<const unsigned char *>(bytes.data()), int(bytes.size())));
        require(data != nullptr, "Binary parse failed");
        return data;
    }
    static void key(spine::Timeline *line, float t, float x, float y) {
        if (active)
            active->frames[line].push_back({t, x, y, -1});
    }
    static void curve(spine::Timeline *line, float a, float b, float c, float d) {
        if (!active)
            return;
        auto it = active->frames.find(line);
        if (it == active->frames.end())
            return;
        auto &k = it->second.back();
        k.c1 = a;
        k.c2 = b;
        k.c3 = c;
        k.c4 = d;
    }
    void append(spine::Skeleton &sk, spine::Animation &clip, std::vector<Bone> &bones, std::vector<Key> &keys) {
        uint first = uint(bones.size());
        for (uint i = 0; i < sk.getBones().size(); i++) {
            auto b = sk.getBones()[i];
            int parent = b->getParent() ? b->getParent()->getData().getIndex() : -1;
            require(parent < int(i), "Invalid bone order");
            bones.push_back({parent,
                             b->getX(),
                             b->getY(),
                             b->getRotation(),
                             b->getScaleX(),
                             b->getScaleY(),
                             b->getShearX(),
                             b->getShearY(),
                             {},
                             {},
                             {},
                             {},
                             uint(b->getData().getTransformMode())});
        }
        auto &ts = clip.getTimelines();
        for (uint i = 0; i < ts.size(); i++) {
            auto t = ts[i];
            if (t->getRTTI().isExactly(spine::AttachmentTimeline::rtti)) {
                auto at = static_cast<spine::AttachmentTimeline *>(t);
                require(at->getFrameCount() == 1 && at->getFrames()[0] == 0, "Animated mesh selection");
                auto &name = at->getAttachmentNames()[0];
                sk.getSlots()[at->getSlotIndex()]->setAttachment(
                    name.isEmpty() ? nullptr : sk.getAttachment(int(at->getSlotIndex()), name));
                continue;
            }
            auto &values = frames.at(t);
            auto &b = bones.at(first + (t->getPropertyId() & 0xffffff));
            Range range{uint(keys.size()), uint(values.size())};
            if (t->getRTTI().isExactly(spine::RotateTimeline::rtti))
                b.rotate = range;
            else if (t->getRTTI().isExactly(spine::TranslateTimeline::rtti))
                b.translate = range;
            else if (t->getRTTI().isExactly(spine::ScaleTimeline::rtti))
                b.scale = range;
            else if (t->getRTTI().isExactly(spine::ShearTimeline::rtti))
                b.shear = range;
            else
                throw std::runtime_error("Unsupported binary timeline");
            keys.insert(keys.end(), values.begin(), values.end());
        }
    }
};
} // namespace gpu38
