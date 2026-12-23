// Which image descriptor slot holds which picture. Taken out of DkRenderer so it
// can be tested on PC (tests/test_slots.cpp). HolyLauncher change: the highest slot in
// use never goes down when a freed low slot is reused; before, pictures above it
// were forgotten and their slots handed to others while still on screen.
#pragma once

#include <array>

namespace nvg {

    template <int Max>
    class ImageSlots {
    public:
        // The slot of this picture, or a new one (isNew: its descriptor must be written). -1: all taken.
        int acquire(int image, bool &isNew) {
            isNew = false;
            int free = m_last + 1;
            for (int slot = 0; slot <= m_last; slot++) {
                if (m_map[slot] == image) return slot;
                if (m_map[slot] == 0 && free == m_last + 1) free = slot;
            }
            if (free >= Max) return -1;
            m_map[free] = image;
            if (free > m_last) m_last = free;
            isNew = true;
            return free;
        }

        void release(int image) {
            for (int slot = 0; slot <= m_last; slot++) {
                if (m_map[slot] == image) m_map[slot] = 0;
            }
        }

    private:
        std::array<int, Max> m_map{};
        int m_last = 0;
    };

}
