// SPDX-License-Identifier: GPL-2.0-or-later
#include <KWayland/Client/registry.h>
#include <KWayland/Client/fakeinput.h>
#include <QCoreApplication>
#include <QThread>
#include <QPointF>
#include <wayland-client.h>

// Compiled and run inside the temporary test directory only.
int main(int argc, char **argv)
{
    using namespace KWayland::Client;
    QCoreApplication app(argc, argv);
    if (qgetenv("WAYLAND_DISPLAY") != "test-vlccraft" ||
        qEnvironmentVariable("XDG_RUNTIME_DIR") != app.applicationDirPath() + "/runtime")
        return 1;
    auto *display = wl_display_connect("test-vlccraft");
    if (!display)
        return 2;
    Registry registry;
    FakeInput *input = nullptr;
    QObject::connect(&registry, &Registry::fakeInputAnnounced, [&](uint32_t name, uint32_t version) {
        input = registry.createFakeInput(name, version, &registry);
    });
    registry.create(display);
    registry.setup();
    wl_display_roundtrip(display);
    if (!input)
        return 3;
    input->authenticate("VLCCraft GUI test", "Virtual compositor double click");
    wl_display_roundtrip(display);
    input->requestPointerMoveAbsolute(QPointF(800, 450));
    wl_display_roundtrip(display);
    QThread::msleep(120);
    for (int i = 0; i < 2; ++i)
    {
        input->requestPointerButtonClick(Qt::LeftButton);
        wl_display_roundtrip(display);
        QThread::msleep(80);
    }
}
