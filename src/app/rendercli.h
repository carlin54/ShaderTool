#ifndef RENDERCLI_H
#define RENDERCLI_H

class QVulkanInstance;
#include <QStringList>

namespace RenderCli {
// True when argv asks for headless rendering (`--render`).
bool requested(const QStringList &args);
// Renders a project to a PNG (single frame) or animated GIF/WebP through the real preview paths
// (raster QVulkanWindow or ray-tracing window). Returns a process exit code.
int run(QVulkanInstance *vulkan, const QStringList &args);
}

#endif
