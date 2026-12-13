#include <QApplication>
#include <QCoreApplication>
#include <QVersionNumber>
#include <QVulkanInstance>

#include "mainwindow.h"
#include "rendercli.h"

int main(int argc, char *argv[])
{
#ifdef Q_OS_LINUX
    if (qEnvironmentVariableIsSet("XDG_CURRENT_DESKTOP"))
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
#endif
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("ShaderTool"));
    QCoreApplication::setOrganizationName(QStringLiteral("ShaderTool"));

    QVulkanInstance vulkan;
    vulkan.setApiVersion(QVersionNumber(1, 2));
    if (qEnvironmentVariableIsSet("QT_VULKAN_DEBUG"))
        vulkan.setLayers(QByteArrayList() << QByteArrayLiteral("VK_LAYER_KHRONOS_validation"));
    if (!vulkan.create()) {
        qFatal("Failed to create Vulkan instance: %d", vulkan.errorCode());
        return 1;
    }

    if (RenderCli::requested(app.arguments()))
        return RenderCli::run(&vulkan, app.arguments());

    MainWindow w(&vulkan);
    w.show();
    // `ShaderTool path/to/project.json` opens that project on startup.
    const QStringList args = app.arguments();
    if (args.size() > 1 && !args.at(1).startsWith(QLatin1Char('-')))
        w.openProjectPath(args.at(1));
    return app.exec();
}
