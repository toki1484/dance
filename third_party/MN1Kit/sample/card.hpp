#pragma once
#include <glm/mat4x4.hpp>

namespace demo {
// Construct and destroy while the same OpenGL 3.3 context is current.
class Card {
    unsigned program=0, vao=0, vbo=0;
    int transform=-1, common=0, letters[3]{};
public:
    Card();
    ~Card();
    Card(const Card&)=delete;
    Card& operator=(const Card&)=delete;
    // 0 = left, 1 = right. Omit for a monocular preview without eye badges.
    void draw(const glm::mat4& panelMM, int viewIndex=-1);
};
}
