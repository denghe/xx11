#pragma once
#include "pch.h"
#include <string_view>

// Both snake scenes show the same top-right badge, so a CPU run and a GPU run
// are distinguishable at a glance and screenshots of the two scenes line up.
namespace snake {
    inline constexpr xx::RGBA8 GpuBadgeColor{96, 165, 255, 255};
    inline constexpr xx::RGBA8 CpuBadgeColor{255, 176, 87, 255};

    // Position is the top-left corner (anchor 7); text grows right and down.
    inline void MakeBackendBadge(xx::Node& ui, xx::Frame const& dot, std::string_view title,
                                 std::string_view subtitle, xx::RGBA8 color) {
        ui.Make<xx::Image>()->Init(9, {336, 392}, xx::GameBase::a7, dot, {296, 104}, false,
            xx::ImageRadians::Zero, {25, 38, 49, 255});
        ui.Make<xx::Label>()->Init(10, {352, 384}, xx::GameBase::a7, 60, color).SetText(title);
        ui.Make<xx::Label>()->Init(10, {352, 316}, xx::GameBase::a7, 15, {151, 171, 187, 255}).SetText(subtitle);
    }
}
