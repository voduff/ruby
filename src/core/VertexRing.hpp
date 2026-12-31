#pragma once
// Memory of the graphics card's driver that vertices can be written to directly, from any thread.
//
// The engine gives the vertices of each batch node to OpenGL with glBufferSubData(), which copies them on the game's
// thread. Here the threads that place the sprites also write the vertices to where the graphics card reads them. The
// memory is used in turns, one part per frame, so that nothing is written that is still being read.
//
// Needs OpenGL 4.4. Without it, everything stays with the engine.
#include <Geode/Geode.hpp>

#include <cstdint>

namespace ruby {

class VertexRing {
public:
    using Quad = cocos2d::ccV3F_C4B_T2F_Quad;

    /// Returns room for this many quads for one frame, or nullptr.
    Quad* begin(int quads) {
        HGLRC const context = wglGetCurrentContext();
        if (context != m_context) {
            // A new window, with a new context: everything from the old one is gone.
            *this = {};
            m_context = context;
            m_isUsable = context && load();
        }
        if (!m_isUsable || quads == 0) return nullptr;
        if (quads > m_capacity && !grow(quads + quads / 2)) return nullptr;
        m_part = (m_part + 1) % kParts;
        if (m_fences[m_part]) {
            // As a rule, that part was drawn long ago.
            if (m_clientWaitSync(m_fences[m_part], kFlushCommands, 1000000000ull) == kWaitFailed) return nullptr;
            m_deleteSync(m_fences[m_part]);
            m_fences[m_part] = nullptr;
        }
        return m_memory + static_cast<std::size_t>(m_part) * m_capacity;
    }

    /// After everything of this frame has been drawn.
    void end() { m_fences[m_part] = m_fenceSync(kCommandsComplete, 0); }

    /// CCTextureAtlas::drawQuads() with the vertices from here.
    void draw(cocos2d::CCTextureAtlas* atlas, Quad const* quads) const {
        auto const offset = reinterpret_cast<char const*>(quads) - reinterpret_cast<char const*>(m_memory);
        cocos2d::ccGLBindTexture2D(atlas->m_pTexture->getName());
        m_bindBuffer(kVertices, m_buffer);
        cocos2d::ccGLEnableVertexAttribs(cocos2d::kCCVertexAttribFlag_PosColorTex);
        constexpr GLsizei kStride = sizeof(cocos2d::ccV3F_C4B_T2F);
        m_vertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kStride, reinterpret_cast<void const*>(offset));
        m_vertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, kStride, reinterpret_cast<void const*>(offset + 12));
        m_vertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, kStride, reinterpret_cast<void const*>(offset + 16));
        m_bindBuffer(kIndices, atlas->m_pBuffersVBO[1]);
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(atlas->m_uTotalQuads * 6), GL_UNSIGNED_SHORT, nullptr);
        m_bindBuffer(kVertices, 0);
        m_bindBuffer(kIndices, 0);
    }

    /// Before the window goes away.
    void forget() { *this = {}; }

private:
    static constexpr int kParts = 5;
    static constexpr GLenum kVertices = 0x8892, kIndices = 0x8893, kCommandsComplete = 0x9117, kWaitFailed = 0x911D;
    static constexpr GLbitfield kWrite = 0x2, kPersistent = 0x40, kCoherent = 0x80, kClientStorage = 0x200, kFlushCommands = 0x1;

    using Sync = void*;
    void(APIENTRY* m_genBuffers)(GLsizei, GLuint*) = nullptr;
    void(APIENTRY* m_deleteBuffers)(GLsizei, GLuint const*) = nullptr;
    void(APIENTRY* m_bindBuffer)(GLenum, GLuint) = nullptr;
    void(APIENTRY* m_bufferStorage)(GLenum, std::ptrdiff_t, void const*, GLbitfield) = nullptr;
    void*(APIENTRY* m_mapBufferRange)(GLenum, std::ptrdiff_t, std::ptrdiff_t, GLbitfield) = nullptr;
    void(APIENTRY* m_vertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, void const*) = nullptr;
    Sync(APIENTRY* m_fenceSync)(GLenum, GLbitfield) = nullptr;
    GLenum(APIENTRY* m_clientWaitSync)(Sync, GLbitfield, unsigned long long) = nullptr;
    void(APIENTRY* m_deleteSync)(Sync) = nullptr;

    bool load() {
        auto const get = [](auto& function, char const* name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(wglGetProcAddress(name));
            return function != nullptr;
        };
        return get(m_genBuffers, "glGenBuffers") && get(m_deleteBuffers, "glDeleteBuffers") && get(m_bindBuffer, "glBindBuffer") &&
               get(m_bufferStorage, "glBufferStorage") && get(m_mapBufferRange, "glMapBufferRange") &&
               get(m_vertexAttribPointer, "glVertexAttribPointer") && get(m_fenceSync, "glFenceSync") &&
               get(m_clientWaitSync, "glClientWaitSync") && get(m_deleteSync, "glDeleteSync");
    }

    bool grow(int quads) {
        for (Sync& fence : m_fences) {
            if (fence) m_deleteSync(fence);
            fence = nullptr;
        }
        if (m_buffer) m_deleteBuffers(1, &m_buffer);  // OpenGL keeps it for as long as something is drawn from it
        m_buffer = 0;
        m_memory = nullptr;
        m_capacity = 0;
        auto const size = static_cast<std::ptrdiff_t>(quads) * kParts * static_cast<std::ptrdiff_t>(sizeof(Quad));
        m_genBuffers(1, &m_buffer);
        m_bindBuffer(kVertices, m_buffer);
        m_bufferStorage(kVertices, size, nullptr, kWrite | kPersistent | kCoherent | kClientStorage);
        m_memory = static_cast<Quad*>(m_mapBufferRange(kVertices, 0, size, kWrite | kPersistent | kCoherent));
        m_bindBuffer(kVertices, 0);
        if (!m_memory) {
            m_isUsable = false;
            geode::log::warn("no direct access to the graphics card's memory, so vertices take the usual way");
            return false;
        }
        m_capacity = quads;
        return true;
    }

    HGLRC m_context = nullptr;
    bool m_isUsable = false;
    GLuint m_buffer = 0;
    Quad* m_memory = nullptr;
    int m_capacity = 0, m_part = 0;
    Sync m_fences[kParts] = {};
};

}  // namespace ruby
