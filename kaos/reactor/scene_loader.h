#pragma once

#include "kaos/reactor/scene_3d.h"
#include <QString>

namespace kaos::reactor {

struct SceneLoader {
    static Scene3D load(const QString& path);
};

} // namespace kaos::reactor
