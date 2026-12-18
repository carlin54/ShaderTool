#ifndef RTPREVIEWWINDOW_H
#define RTPREVIEWWINDOW_H

#include <QElapsedTimer>
#include <QImage>
#include <QWindow>
#include <QMutex>
#include <QPointF>
#include <QVector>

#include "meshloader.h"
#include "customvulkandevice.h"
#include "hostuniforms.h"
#include "raytracestages.h"
#include "rtpreviewengine.h"

class QVulkanInstance;
class QTimer;
class QExposeEvent;
class QResizeEvent;

// Embedded Vulkan preview using a custom VkDevice (RT + buffer device address). Not QVulkanWindow.
class RtPreviewWindow : public QWindow
{
    Q_OBJECT
public:
    explicit RtPreviewWindow(QVulkanInstance *inst, QWindow *parent = nullptr);
    ~RtPreviewWindow() override;

    void setVulkanInstance(QVulkanInstance *inst)
    {
        m_qInst = inst;
        QWindow::setVulkanInstance(inst);
    }
    void setRayTracePayload(const QVector<RayTraceStageBinary> &stages,
                            quint32 maxPipelineRayRecursionDepth = 0,
                            const QString &meshPath = QString(),
                            const MeshLoadOptions &meshOptions = {});

    // Deterministic export: if < 0, use real elapsed timer; else override simulation time (ms).
    void setSimulationTimeOverrideMs(float ms) { m_simTimeOverrideMs = ms; }
    // Overrides the accumulated drag (orbit) input, as if the user had dragged by (x, y) pixels.
    void setDragAccum(float x, float y) { m_dragAccumX = x; m_dragAccumY = y; }
    // Renders one frame synchronously and returns the traced image (empty on failure).
    QImage grabFrame();
    // Last pipeline/scene build error, empty when the preview is valid.
    QString lastBuildError() const { return m_lastBuildError; }
    void setPreferredGpuName(const QString &name);
    void resetGpuErrorAnnouncement();

signals:
    void gpuInitFailed(const QString &message);

protected:
    bool event(QEvent *e) override;
    void exposeEvent(QExposeEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private slots:
    void onFrameTick();

private:
    void ensureGpu();
    bool renderFrameInternal();
    void updateHostUniformsForFrame();
    void releaseGpu();
    void recreateSwapchain();
    void renderFrame();
    void loadInstanceProcs();
    void loadDeviceProcs();
    VkFormat pickStorageCompatibleSurfaceFormat(VkColorSpaceKHR *outColorSpace) const;

    QVulkanInstance *m_qInst = nullptr;

    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR m_pfnGetSurfaceCapabilities = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR m_pfnGetSurfaceFormats = nullptr;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR m_pfnGetPresentModes = nullptr;

    PFN_vkCreateSwapchainKHR m_pfnCreateSwapchainKHR = nullptr;
    PFN_vkDestroySwapchainKHR m_pfnDestroySwapchainKHR = nullptr;
    PFN_vkGetSwapchainImagesKHR m_pfnGetSwapchainImagesKHR = nullptr;
    PFN_vkAcquireNextImageKHR m_pfnAcquireNextImageKHR = nullptr;
    PFN_vkQueuePresentKHR m_pfnQueuePresentKHR = nullptr;

    CustomVulkanDevice m_device;
    RtPreviewEngine m_engine;

    QMutex m_payloadMutex;
    QVector<RayTraceStageBinary> m_pendingStages;
    quint32 m_pendingMaxRecursion = 0;
    bool m_payloadDirty = false;

    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    QVector<VkImage> m_swapImages;
    VkFormat m_swapFormat = VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR m_colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkExtent2D m_swapExtent{};

    VkSemaphore m_imageAvailable = VK_NULL_HANDLE;
    VkSemaphore m_renderFinished = VK_NULL_HANDLE;
    VkFence m_inFlight = VK_NULL_HANDLE;

    VkCommandPool m_cmdPool = VK_NULL_HANDLE;
    VkCommandBuffer m_cmdBuf = VK_NULL_HANDLE;

    QTimer *m_timer = nullptr;
    bool m_swapchainNeedsRebuild = false;
    bool m_gpuErrorEmitted = false;
    QString m_preferredGpuName;

    QElapsedTimer m_simTime;
    QElapsedTimer m_wallTime;
    QElapsedTimer m_lastFrameTimer;
    quint64 m_frameIndex = 0;
    HostUniforms m_host{};
    QPointF m_lastMouseInside;
    bool m_mouseInside = false;
    uint32_t m_buttons = 0;
    float m_scrollX = 0.f;
    float m_scrollY = 0.f;
    float m_scrollAccumX = 0.f;
    float m_scrollAccumY = 0.f;
    float m_dragAccumX = 0.f;
    float m_dragAccumY = 0.f;
    float m_panAccumX = 0.f;
    float m_panAccumY = 0.f;
    QPointF m_lastDragPos;
    QPointF m_lastPanPos;
    float m_simTimeOverrideMs = -1.f;
    QString m_pendingMeshPath;
    MeshLoadOptions m_pendingMeshOptions;
    RtSceneGeometry m_scene;
    QString m_lastBuildError;
    QString m_lastAnnouncedBuildError;
};

#endif
