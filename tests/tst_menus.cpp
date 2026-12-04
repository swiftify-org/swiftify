/*
 * Swiftify, a spotify player for desktop
 * Copyright (C) 2026  shred0s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "ViewRig.h"
#include "app/Fonts.h"
#include "spotify/SpotifyTypes.h"
#include <QLineF>
#include <QPointingDevice>
#include <QQmlComponent>
#include <QtQml/qqmlextensionplugin.h>
Q_IMPORT_QML_PLUGIN(SwiftifyPlugin)
using namespace swiftify;
class MenuTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { fonts::loadIconFont(); fonts::loadInterfaceFont(); }
    void menuPositionStaysStableDuringEntry_data() {
        QTest::addColumn<int>("windowHeight");
        QTest::newRow("short-window") << 400;
        QTest::newRow("full-height-window") << 780;
    }
    void menuPositionStaysStableDuringEntry() {
        QFETCH(int, windowHeight);
        testing::ViewRig rig;
        rig.window->resize(1280, windowHeight);
        QQmlComponent component(&rig.engine);
        component.setData("import QtQuick\nimport Swiftify\nItem { width: 1280; height: 400; property alias loader: loader; ToolbarButton { id: anchor; x: 1220; y: 24; size: 40; effect: ToolbarButton.Spin; onClicked: loader.popupAt(anchor, 0, height) } function openMenu() { anchor.clicked() } MenuLoader { id: loader; sourceComponent: PlaybackMenu {} } }", QUrl());
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        qobject_cast<QQuickItem *>(root.get())->setParentItem(rig.window->contentItem());
        rig.window->show();
        for (int opening = 0; opening < 3; ++opening) {
            QVERIFY(QMetaObject::invokeMethod(root.get(), "openMenu"));
            auto *loader = root->property("loader").value<QObject *>();
            auto *menu = loader->property("item").value<QObject *>();
            QVERIFY(menu);
            QVERIFY2(qFuzzyCompare(menu->property("scale").toReal(), 1.0), "Popup scales its own bounds while opening");
            auto *content = menu->property("contentItem").value<QQuickItem *>();
            QVERIFY(content);
            rig.render();
            const QPointF initialPosition = content->mapToScene(QPointF(0, 0));
            const qreal initialX = menu->property("x").toReal();
            const qreal initialY = menu->property("y").toReal();
            for (int tick = 0; tick < 100; ++tick) {
                QTest::qWait(5);
                rig.render();
                QVERIFY2(QLineF(initialPosition, content->mapToScene(QPointF(0, 0))).length() < 1, "Menu follows its animated anchor across the window");
                QVERIFY2(qAbs(menu->property("x").toReal() - initialX) < 1, "Menu moves horizontally while entering");
                QVERIFY2(qAbs(menu->property("y").toReal() - initialY) < 1, "Menu jumps vertically while entering");
            }
            QVERIFY(menu->property("opened").toBool());
            const QString preview = qEnvironmentVariable("SWIFTIFY_MENU_PREVIEW");
            if (!preview.isEmpty()) QVERIFY(rig.render().save(preview));
            QVERIFY(QMetaObject::invokeMethod(root.get(), "openMenu"));
            QTRY_VERIFY(!menu->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(root.get(), "openMenu"));
            QTRY_VERIFY(menu->property("opened").toBool());
            QTest::mouseClick(rig.window.get(), Qt::LeftButton, Qt::NoModifier, QPoint(100, 200));
            QTRY_VERIFY(!menu->property("visible").toBool());
        }
    }

    void songOptionsMenuOpensAtButtonNotMouseCursor() {
        testing::ViewRig rig;
        rig.window->resize(1280, 780);
        QQmlComponent component(&rig.engine);
        component.setData(
            "import QtQuick\n"
            "import Swiftify\n"
            "Item {\n"
            "    id: host\n"
            "    width: 1280; height: 780\n"
            "    property song testSong\n"
            "    property alias menu: songMenu\n"
            "    SongRow { x: 32; y: 120; width: 800; index: 0; song: host.testSong }\n"
            "    SongOptionsMenu { id: songMenu }\n"
            "    Connections {\n"
            "        target: SongMenus\n"
            "        function onRequested(song: song, allowsPlaylistRemoval: bool, allowsQueueRemoval: bool, anchor: Item) {\n"
            "            songMenu.openFor(song, allowsPlaylistRemoval, allowsQueueRemoval, anchor)\n"
            "        }\n"
            "    }\n"
            "}\n",
            QUrl());
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));

        Song song;
        song.uri = QStringLiteral("spotify:track:menuAnchor");
        song.name = QStringLiteral("Anchor Track");
        song.artists = QStringLiteral("Artist");
        song.albumName = QStringLiteral("Album");
        song.durationMs = 180'000;
        root->setProperty("testSong", QVariant::fromValue(song));

        qobject_cast<QQuickItem *>(root.get())->setParentItem(rig.window->contentItem());
        rig.window->show();
        testing::ViewRig::settle();
        rig.render();

        auto *more = root->findChild<QQuickItem *>(QStringLiteral("songMoreButton"));
        auto *menu = root->property("menu").value<QObject *>();
        QVERIFY(more && menu);

        // leave the mouse cursor far away in the top-left corner, then tap the
        // three-dots button via touch
        QTest::mouseMove(rig.window.get(), QPoint(40, 40));
        testing::ViewRig::settle();

        std::unique_ptr<QPointingDevice> touch(QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen));
        const QPoint tapPoint = more->mapToScene(QPointF(more->width() / 2, more->height() / 2)).toPoint();
        QTest::touchEvent(rig.window.get(), touch.get()).press(0, tapPoint);
        testing::ViewRig::settle();
        QTest::touchEvent(rig.window.get(), touch.get()).release(0, tapPoint);
        QTRY_VERIFY(menu->property("opened").toBool());

        auto *content = menu->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        rig.render();
        const QPointF anchorPos = more->mapToScene(QPointF(0, 0));
        const QPointF menuPos = content->mapToScene(QPointF(0, 0));
        QVERIFY2(qAbs(menuPos.x() - anchorPos.x()) < 32, "Menu did not open horizontally at the button");
        QVERIFY2(qAbs(menuPos.y() - (anchorPos.y() + more->height())) < 32, "Menu did not open vertically below the button");

        // tapping the same button again closes the menu
        QTest::touchEvent(rig.window.get(), touch.get()).press(0, tapPoint);
        testing::ViewRig::settle();
        QTest::touchEvent(rig.window.get(), touch.get()).release(0, tapPoint);
        QTRY_VERIFY(!menu->property("visible").toBool());
    }
};
QTEST_MAIN(MenuTest)
#include "tst_menus.moc"
