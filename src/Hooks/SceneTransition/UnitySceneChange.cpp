#include "beatsaber-hook/shared/utils/il2cpp-utils.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "NEHooks.h"
#include "NECaches.h"

#include <optional>

#include "UnityEngine/SceneManagement/SceneManager.hpp"
#include "UnityEngine/SceneManagement/Scene.hpp"

using namespace UnityEngine;

static std::optional<int32_t> gameCoreSceneHandle;

MAKE_HOOK_MATCH(SceneManager_Internal_ActiveSceneChanged, &UnityEngine::SceneManagement::SceneManager::Internal_ActiveSceneChanged,
                void, UnityEngine::SceneManagement::Scene previousActiveScene, UnityEngine::SceneManagement::Scene newActiveScene) {

  if (newActiveScene.IsValid()) {
    const auto sceneName = newActiveScene.name;
    if (sceneName == "GameCore") {
      gameCoreSceneHandle = newActiveScene.handle;
    } else if (sceneName != "EmptyTransition") {
      Hooks::setNoodleHookEnabled(false);
    }
  }

  SceneManager_Internal_ActiveSceneChanged(previousActiveScene, newActiveScene);
}

MAKE_HOOK_MATCH(SceneManager_Internal_SceneUnloaded, &UnityEngine::SceneManagement::SceneManager::Internal_SceneUnloaded,
                void, UnityEngine::SceneManagement::Scene scene) {
  SceneManager_Internal_SceneUnloaded(scene);

  if (gameCoreSceneHandle == scene.handle) {
    gameCoreSceneHandle.reset();
    // Restart can bypass level setup and leave destroyed controllers in the linked-note cache.
    NECaches::ClearNoteCaches();
  }
}

void SceneManager_Internal() {
  INSTALL_HOOK(NELogger::Logger, SceneManager_Internal_ActiveSceneChanged);
  INSTALL_HOOK(NELogger::Logger, SceneManager_Internal_SceneUnloaded);
}

NEInstallHooks(SceneManager_Internal)