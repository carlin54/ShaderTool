#include "rendercli.h"

#include "meshloader.h"
#include "pathutils.h"
#include "previewvulkanwindow.h"
#include "rtpreviewwindow.h"
#include "shadercompiler.h"
#include "shaderproject.h"
#include "shaderprojectjson.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <functional>

namespace {

QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

bool waitExposed(QWindow *w)
{
    QElapsedTimer t;
    t.start();
    while (!w->isExposed() && t.elapsed() < 10000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(10);
    }
    return w->isExposed();
}

bool compileStage(const ShaderStage &s, QByteArray *spirv)
{
    const ShaderCompileResult r =
        ShaderCompiler::compileHLSL(s.source, ShaderStageHelpers::dxcProfile(s.kind), s.entry);
    if (!r.ok) {
        err() << "Compile failed (" << s.kind << " / " << s.entry << "):\n" << r.stderrText << "\n";
        err().flush();
        return false;
    }
    *spirv = r.spirv;
    return true;
}

QString resolveRelative(const QString &projectFile, const QString &path)
{
    if (path.isEmpty())
        return QString();
    if (QFileInfo(path).isAbsolute())
        return QFileInfo::exists(path) ? path : QString();
    const QString abs = PathUtils::safeResolveUnderProject(projectFile, path);
    return QFileInfo::exists(abs) ? abs : QString();
}

bool encode(const QString &framesDir, int frameCount, int fps, const QString &outPath)
{
    if (outPath.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) {
        const QString last = framesDir + QStringLiteral("/frame_%1.png").arg(frameCount - 1, 5, 10, QLatin1Char('0'));
        QFile::remove(outPath);
        return QFile::copy(last, outPath);
    }
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty()) {
        err() << "ffmpeg not found on PATH (needed for GIF/WebP output).\n";
        return false;
    }
    QStringList a;
    a << QStringLiteral("-y") << QStringLiteral("-loglevel") << QStringLiteral("error")
      << QStringLiteral("-framerate") << QString::number(fps) << QStringLiteral("-i")
      << framesDir + QStringLiteral("/frame_%05d.png");
    if (outPath.endsWith(QStringLiteral(".webp"), Qt::CaseInsensitive)) {
        a << QStringLiteral("-c:v") << QStringLiteral("libwebp_anim") << QStringLiteral("-loop") << QStringLiteral("0")
          << QStringLiteral("-qscale:v") << QStringLiteral("75") << outPath;
    } else {
        a << QStringLiteral("-vf")
          << QStringLiteral("split[s0][s1];[s0]palettegen=stats_mode=diff[p];[s1][p]paletteuse=dither=bayer:bayer_scale=4")
          << QStringLiteral("-loop") << QStringLiteral("0") << outPath;
    }
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start(ffmpeg, a);
    if (!proc.waitForFinished(300000) || proc.exitCode() != 0) {
        err() << "ffmpeg failed:\n" << QString::fromUtf8(proc.readAllStandardOutput()) << "\n";
        return false;
    }
    return true;
}

} // namespace

bool RenderCli::requested(const QStringList &args)
{
    return args.contains(QStringLiteral("--render"));
}

int RenderCli::run(QVulkanInstance *vulkan, const QStringList &args)
{
    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("Headless render of a ShaderTool project."));
    p.addHelpOption();
    p.addOption({QStringLiteral("render"), QStringLiteral("Project .json to render."), QStringLiteral("project")});
    p.addOption({QStringLiteral("out"), QStringLiteral("Output .gif, .webp or .png."), QStringLiteral("file")});
    p.addOption({QStringLiteral("mesh"), QStringLiteral("Mesh .obj/.gltf/.glb (overrides the project's meshPath)."),
                 QStringLiteral("file")});
    p.addOption({QStringLiteral("mesh-original-scale"),
                 QStringLiteral("Keep the mesh's own scale and position instead of fitting it to a unit sphere.")});
    p.addOption({QStringLiteral("size"), QStringLiteral("Output size WxH (default 480x360)."), QStringLiteral("WxH"),
                 QStringLiteral("480x360")});
    p.addOption({QStringLiteral("seconds"), QStringLiteral("Animation length (default 3)."), QStringLiteral("s"),
                 QStringLiteral("3")});
    p.addOption({QStringLiteral("fps"), QStringLiteral("Frames per second (default 15)."), QStringLiteral("fps"),
                 QStringLiteral("15")});
    p.addOption({QStringLiteral("start"), QStringLiteral("Simulation time of the first frame in ms (default 0)."),
                 QStringLiteral("ms"), QStringLiteral("0")});
    p.addOption({QStringLiteral("orbit"),
                 QStringLiteral("Simulated horizontal mouse drag in pixels per second (turntable for orbit-camera "
                                "shaders; 628 = one turn/s for the bundled examples)."),
                 QStringLiteral("px"), QStringLiteral("0")});
    p.addOption({QStringLiteral("drag-y"), QStringLiteral("Constant vertical drag offset in pixels (camera pitch)."),
                 QStringLiteral("px"), QStringLiteral("0")});
    p.process(args);

    const QString projectPath = QFileInfo(p.value(QStringLiteral("render"))).absoluteFilePath();
    const QString outPath = QFileInfo(p.value(QStringLiteral("out"))).absoluteFilePath();
    if (p.value(QStringLiteral("out")).isEmpty()) {
        err() << "--out is required.\n";
        return 2;
    }
    const QStringList wh = p.value(QStringLiteral("size")).split(QLatin1Char('x'));
    const int width = wh.size() == 2 ? wh[0].toInt() : 480;
    const int height = wh.size() == 2 ? wh[1].toInt() : 360;
    const double seconds = p.value(QStringLiteral("seconds")).toDouble();
    const int fps = std::max(1, p.value(QStringLiteral("fps")).toInt());
    const float startMs = p.value(QStringLiteral("start")).toFloat();
    const float orbit = p.value(QStringLiteral("orbit")).toFloat();
    const float dragY = p.value(QStringLiteral("drag-y")).toFloat();
    const bool still = outPath.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive);
    const int frameCount = still ? 1 : std::max(1, int(std::lround(seconds * fps)));

    QFile f(projectPath);
    if (!f.open(QIODevice::ReadOnly)) {
        err() << "Cannot read " << projectPath << "\n";
        return 2;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    QString perr;
    if (!doc.isObject() || !ShaderProjectJson::validateAgainstSchema(doc.object(), &perr)) {
        err() << "Invalid project: " << perr << "\n";
        return 2;
    }
    const ShaderProject proj = ShaderProject::fromJson(doc.object(), &perr);
    const QString sem = ShaderProject::validationMessage(proj);
    if (!perr.isEmpty() || !sem.isEmpty()) {
        err() << "Invalid project: " << perr << sem << "\n";
        return 2;
    }

    QString meshPath = p.value(QStringLiteral("mesh"));
    meshPath = meshPath.isEmpty() ? resolveRelative(projectPath, proj.meshPath) : QFileInfo(meshPath).absoluteFilePath();
    MeshLoadOptions meshOptions;
    meshOptions.fitToUnitSphere = proj.meshFitToUnitSphere && !p.isSet(QStringLiteral("mesh-original-scale"));
    if (!meshPath.isEmpty()) {
        MeshData mesh;
        QString meshErr;
        if (!loadMeshFileCached(meshPath, &mesh, meshOptions, &meshErr)) {
            err() << "Mesh: " << meshErr << "\n";
            return 2;
        }
        for (const QString &w : mesh.warnings)
            err() << "Mesh warning: " << w << "\n";
    }

    QTemporaryDir frames;
    std::function<QImage()> grab;
    std::function<void(float, float)> setTime;
    QWindow *window = nullptr;
    PreviewVulkanWindow *raster = nullptr;
    RtPreviewWindow *rt = nullptr;

    if (proj.pipelineKind == QStringLiteral("raster")) {
        QVector<RasterStageBinary> bins;
        for (const ShaderStage &s : proj.stages) {
            if (!ShaderStageHelpers::isSupportedInRasterPreview(s.kind) || s.source.trimmed().isEmpty())
                continue;
            RasterStageBinary b;
            b.stage = ShaderStageHelpers::vkStageFlag(s.kind);
            b.entry = s.entry;
            if (!compileStage(s, &b.spirv))
                return 1;
            bins.append(b);
        }
        QVector<QImage> textures;
        QJsonArray texArr = proj.textures;
        std::vector<QJsonObject> sorted;
        for (const QJsonValue &v : texArr)
            sorted.push_back(v.toObject());
        std::sort(sorted.begin(), sorted.end(), [](const QJsonObject &a, const QJsonObject &b) {
            return a.value(QStringLiteral("slot")).toInt() < b.value(QStringLiteral("slot")).toInt();
        });
        for (const QJsonObject &o : sorted) {
            QImage img(resolveRelative(projectPath, o.value(QStringLiteral("path")).toString()));
            if (img.isNull()) {
                img = QImage(1, 1, QImage::Format_RGBA8888);
                img.fill(Qt::magenta);
            }
            textures.append(img);
        }
        RasterPreviewPipeline::BlendMode bm = RasterPreviewPipeline::BlendOff;
        if (proj.blend == QStringLiteral("alpha"))
            bm = RasterPreviewPipeline::BlendAlpha;
        else if (proj.blend == QStringLiteral("additive"))
            bm = RasterPreviewPipeline::BlendAdditive;

        raster = new PreviewVulkanWindow;
        raster->setVulkanInstance(vulkan);
        raster->resize(width, height);
        raster->setRasterPayload(bins, textures, meshPath, bm, meshOptions);
        window = raster;
        grab = [raster]() { return raster->grabRgb(); };
        setTime = [raster](float ms, float drag) {
            raster->setSimulationTimeOverrideMs(ms);
            raster->setDragAccum(drag, 0.f);
        };
    } else if (proj.pipelineKind == QStringLiteral("raytrace")) {
        QVector<RayTraceStageBinary> bins;
        for (const ShaderStage &s : proj.stages) {
            RayTraceStageBinary b;
            b.kind = s.kind;
            b.entry = s.entry;
            if (!compileStage(s, &b.spirv))
                return 1;
            bins.append(b);
        }
        rt = new RtPreviewWindow(vulkan);
        rt->setVulkanInstance(vulkan);
        rt->resize(width, height);
        rt->setRayTracePayload(bins, proj.maxPipelineRayRecursionDepth, meshPath, meshOptions);
        window = rt;
        grab = [rt]() { return rt->grabFrame(); };
        setTime = [rt](float ms, float drag) {
            rt->setSimulationTimeOverrideMs(ms);
            rt->setDragAccum(drag, 0.f);
        };
    } else {
        err() << "Headless rendering supports raster and raytrace projects only.\n";
        return 2;
    }

    window->show();
    if (!waitExposed(window)) {
        err() << "Preview window was never exposed (is a display / Xvfb available?).\n";
        return 1;
    }

    auto applyDrag = [&](float ms, float drag) {
        setTime(ms, drag);
        if (raster)
            raster->setDragAccum(drag, dragY);
        if (rt)
            rt->setDragAccum(drag, dragY);
    };

    // Warm-up frame: builds the pipeline and acceleration structures.
    applyDrag(startMs, 0.f);
    if (grab().isNull() && rt && !rt->lastBuildError().isEmpty()) {
        err() << "Ray-tracing build failed: " << rt->lastBuildError() << "\n";
        return 1;
    }

    for (int i = 0; i < frameCount; ++i) {
        const float tSec = float(i) / float(fps);
        applyDrag(startMs + tSec * 1000.f, orbit * tSec);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        const QImage img = grab();
        if (img.isNull()) {
            err() << "Frame " << i << " grab failed.\n";
            return 1;
        }
        if (!img.save(frames.path() + QStringLiteral("/frame_%1.png").arg(i, 5, 10, QLatin1Char('0'))))
            return 1;
    }

    if (!encode(frames.path(), frameCount, fps, outPath))
        return 1;
    err() << "Wrote " << outPath << " (" << frameCount << " frames, " << width << "x" << height << ")\n";
    err().flush();
    delete window;
    return 0;
}
