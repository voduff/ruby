#pragma once
#include <Geode/Geode.hpp>

namespace ruby {

/// Whether the engine functions that Ruby replaces or calls from other threads are untouched. If another mod hooks one
/// of them, its hook has to keep working, and nobody wrote it for several threads: Ruby then stays out of the way.
bool isEngineUntouched();

/// Whether the sprite's class inherits the engine's own functions for sorting and placing sprites. Safe on any thread.
bool isPlainSprite(cocos2d::CCSprite* sprite);

/// The same for the functions that ObjectPainter needs, and for the level objects' classes.
bool isGameUntouched();
bool isPlainObject(GameObject* object);

/// CCTextureAtlas::updateQuad() writes two fields that all sprites of a batch node share, every time, even if they
/// don't change. Several threads would spend their time passing that piece of memory around. This replaces the
/// function by one that does the same, but only writes them if there is something to change.
bool patchUpdateQuad();

/// Whether nobody has changed what ObjectMover does itself.
bool canMoveObjects();

/// The engine's glfwSwapBuffers(), or nullptr if it isn't where it should be.
void (*swapFunction())(void* window);

}  // namespace ruby
