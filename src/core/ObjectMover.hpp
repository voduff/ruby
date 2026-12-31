#pragma once
// GJBaseGameLayer::moveObjects(), on the game's own thread and with exactly its arithmetic.
//
// The game touches one object after the other, and waits for the memory of each. This asks for the memory of the next
// ones ahead of time, and only calls updateObjectSection() for objects that leave their section of the level.
#include "SectionCuller.hpp"

namespace ruby {

class ObjectMover {
public:
    static void move(GJBaseGameLayer* layer, cocos2d::CCArray* array, double dx, double dy) {
        if (!array) return;
        at<int>(layer, kMovedCount) += static_cast<int>(array->count());
        auto const* data = array->data;
        for (unsigned int i = 0; i < data->num && data->arr[i]; ++i) {
            if (i + kAhead < data->num) prefetch(data->arr[i + kAhead]);
            auto* const object = static_cast<GameObject*>(data->arr[i]);
            place(layer, object, dx, dy);
            if (leavesSection(layer, object)) layer->updateObjectSection(object);
        }
        layer->updateDisabledObjectsLastPos(array);
    }

    static void place(GJBaseGameLayer* layer, GameObject* object, double dx, double dy) {
        int const step = at<int>(layer, kStep);
        if (!at<bool>(object, 0x512) && at<int>(object, 0x4dc) != step) {
            at<float>(object, 0x4d0) = static_cast<float>(object->m_positionX);
            at<float>(object, 0x4d4) = static_cast<float>(object->m_positionY);
            at<int>(object, 0x4dc) = step;
        }
        at<std::uint16_t>(object, 0x368) = 0x101;
        if (dx != 0.0 && !at<bool>(object, 0x2c8)) object->m_positionX = dx + object->m_positionX;
        if (dy != 0.0) object->m_positionY = dy + object->m_positionY;
        at<std::uint16_t>(object, 0x351) = 0x101;
    }

    static bool leavesSection(GJBaseGameLayer* layer, GameObject* object) {
        if (object->m_outerSectionIndex < 0) return false;
        double const x = object->m_positionX, y = object->m_positionY;
        if (!(x > 0.0 && x < kFar && y > 0.0 && y < kFar)) return true;  // let the game decide
        return static_cast<int>(static_cast<double>(at<float>(layer, kFactorX)) * x) != object->m_outerSectionIndex ||
               static_cast<int>(static_cast<double>(at<float>(layer, kFactorY)) * y) != object->m_middleSectionIndex;
    }

private:
    enum Field : std::size_t { kStep = 0x3e0, kFactorX = 0x36a0, kFactorY = 0x36a4, kMovedCount = 0x3724 };
    static constexpr double kFar = 1000000.0;
    static constexpr unsigned int kAhead = 10;

    static void prefetch(void const* object) {
        for (int offset : {0x270, 0x2c0, 0x340, 0x3a8, 0x3c0, 0x4c0, 0x500}) _mm_prefetch(static_cast<char const*>(object) + offset, _MM_HINT_T0);
    }
};

}  // namespace ruby
