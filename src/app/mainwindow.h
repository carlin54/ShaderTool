#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSet>
#include <QString>

#include <functional>

#include "meshloader.h"
#include "shaderproject.h"

class QCloseEvent;
class QLabel;
class QTextEdit;
class QVulkanInstance;
class PreviewVulkanWindow;
class RtPreviewWindow;
class ComputePreviewWindow;
class QStackedWidget;
class QAction;
class QMenu;
class QTabWidget;
class QComboBox;
class QLineEdit;
class QListWidget;
class StagePage;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    /** Opens a .json/.stproj project (used for `ShaderTool <project>` on the command line). */
    bool openProjectPath(const QString &path);
    explicit MainWindow(QVulkanInstance *vulkanInstance, QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *e) override;

private slots:
    void compile();
    void newProject();
    void openProject();
    void saveProject();
    void saveProjectAs();
    void onEditorChanged();
    void onPipelineKindChanged(int index);
    void loadExampleHello();
    void loadExampleWarm();
    void loadExampleMeshObj();
    void loadExampleRtMinimal();
    void showExportDialog();
    void addShaderStage();
    void removeCurrentStage();
    void findInEditor();
    void findNext();
    void addTexture();
    void removeTexture();
    void exportBundle();

private:
    void setupDefaultUi();
    void rebuildStageEditors(const ShaderProject &p);
    StagePage *findStagePage(const QString &kind) const;
    void applyShaderProject(const ShaderProject &p);
    ShaderProject shaderProjectFromEditors() const;
    QString snapshotKey() const;
    void tryCompileAndUpload(bool showErrors);
    void compileRaytraceProject(bool showErrors);
    void compileComputeProject(bool showErrors);
    void updateCompileUi();
    void setCompileStatus(bool ok);
    void updateMeshStatus();
    MeshLoadOptions currentMeshOptions() const;
    // Parses a mesh on a worker thread into the mesh cache, then runs onDone on the UI thread. Large meshes
    // used to be parsed on the UI thread (inside the Vulkan render callback), freezing the editor.
    void startMeshLoad(const QString &absPath, const MeshLoadOptions &options, std::function<void()> onDone);
    void openMeshFile(const QString &absPath);
    void updatePreviewStackForPipelineKind();
    void addRecentFile(const QString &path);
    void rebuildRecentMenu();
    bool openProjectFromPath(const QString &path, QString *errorOut);
    void loadExampleFromJson(const QByteArray &json, const QString &titleForDirty);
    // File that relative asset paths (mesh, textures) are resolved against: the project .json, or the
    // extracted project.json inside the temp dir when a .stproj bundle is open.
    QString assetBaseFile() const;
    // Resolves a project asset path (absolute, or relative to assetBaseFile()) to an existing absolute path.
    QString resolveAssetPath(const QString &path) const;
    bool confirmDiscardChanges(const QString &title);

    QVulkanInstance *m_vulkanInstance = nullptr;
    PreviewVulkanWindow *m_previewWindow = nullptr;
    RtPreviewWindow *m_rtPreviewWindow = nullptr;
    ComputePreviewWindow *m_computePreviewWindow = nullptr;
    QStackedWidget *m_previewStack = nullptr;

    QTabWidget *m_stageTabs = nullptr;
    QComboBox *m_pipelineKindCombo = nullptr;
    QComboBox *m_blendCombo = nullptr;
    QLabel *m_meshNameLabel = nullptr;
    QLabel *m_meshStatusIcon = nullptr;
    QString m_meshAbsolutePath;
    bool m_shaderNeedsMesh = false;
    bool m_meshFitToUnitSphere = true;
    QAction *m_meshFitAction = nullptr;
    QSet<QString> m_meshLoadsInFlight;
    QTextEdit *m_compileLog = nullptr;

    QString m_currentPath;
    bool m_dirty = false;
    QString m_lastGoodSnapshot;

    ShaderProject m_loadedProject;

    QListWidget *m_textureList = nullptr;

    QAction *m_compileAction = nullptr;
    QLabel *m_compileStatusIcon = nullptr;
    QMenu *m_recentMenu = nullptr;
    QString m_lastFindString;
    QString m_bundleTempDir;
};

#endif
